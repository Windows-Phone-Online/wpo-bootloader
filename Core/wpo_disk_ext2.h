/*
 * SPDX-License-Identifier: MIT
 * WPO First-Party Bootloader Core — Generic Read-Only GPT + ext2 Loader
 * Device-agnostic: works on any Windows Phone eMMC / SD GPT partition table.
 */
#ifndef WPO_DISK_EXT2_H
#define WPO_DISK_EXT2_H

#include "wpo_uefi.h"

#define WPO_MAX_PARTS 48

typedef struct {
    char name[40];
    u64  first_lba;
    u64  last_lba;
} wpo_gpt_part;

typedef struct {
    EFI_BLOCK_IO_PROTOCOL *bio;
    u32 media_id;
    u32 block_size;
    u64 last_lba;
    u32 part_count;
    wpo_gpt_part parts[WPO_MAX_PARTS];
} wpo_disk_info;

static i32 wpo_disk_discover(EFI_BOOT_SERVICES *bs, wpo_disk_info *out)
{
    wpo_memzero(out, sizeof(*out));
    UINTN count = 0;
    EFI_HANDLE *handles = (EFI_HANDLE *)0;
    EFI_GUID guid = gEfiBlockIoProtocolGuid;
    if (EFI_ERROR(bs->LocateHandleBuffer(ByProtocol, &guid, (void *)0, &count, &handles)) || count == 0)
        return -1;

    static u8 hdr_buf[512] __attribute__((aligned(64)));
    static u8 ent_buf[16384] __attribute__((aligned(64)));

    i32 found = -1;
    for (UINTN i = 0; i < count; i++) {
        EFI_BLOCK_IO_PROTOCOL *bio = (EFI_BLOCK_IO_PROTOCOL *)0;
        if (EFI_ERROR(bs->HandleProtocol(handles[i], &guid, (void **)&bio)) || !bio || !bio->Media)
            continue;
        if (bio->Media->LogicalPartition || !bio->Media->MediaPresent)
            continue;
        if (bio->Media->BlockSize != 512U || bio->Media->LastBlock < 100000ULL)
            continue;

        if (EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, 1ULL, 512U, hdr_buf)))
            continue;
        if (hdr_buf[0] != 'E' || hdr_buf[1] != 'F' || hdr_buf[2] != 'I' || hdr_buf[3] != ' ' ||
            hdr_buf[4] != 'P' || hdr_buf[5] != 'A' || hdr_buf[6] != 'R' || hdr_buf[7] != 'T')
            continue;

        u64 ent_lba  = rd_u64le(hdr_buf + 72);
        u32 num_ent  = rd_u32le(hdr_buf + 80);
        u32 ent_size = rd_u32le(hdr_buf + 84);
        if (ent_size < 128U || ent_size > 256U || num_ent == 0U)
            continue;
        if (num_ent > 128U) num_ent = 128U;

        u32 read_bytes = num_ent * ent_size;
        if (read_bytes > sizeof(ent_buf)) read_bytes = sizeof(ent_buf);
        read_bytes = (read_bytes + 511U) & ~511U;
        if (EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, ent_lba, read_bytes, ent_buf)))
            continue;

        out->bio        = bio;
        out->media_id   = bio->Media->MediaId;
        out->block_size = bio->Media->BlockSize;
        out->last_lba   = bio->Media->LastBlock;
        out->part_count = 0;

        for (u32 e = 0; e < num_ent && out->part_count < WPO_MAX_PARTS; e++) {
            const u8 *pe = ent_buf + e * ent_size;
            u64 first = rd_u64le(pe + 32);
            u64 last  = rd_u64le(pe + 40);
            if (first == 0ULL && last == 0ULL) continue;

            wpo_gpt_part *p = &out->parts[out->part_count];
            p->first_lba = first;
            p->last_lba  = last;
            u32 k = 0;
            for (; k < 36U; k++) {
                u16 ch = rd_u16le(pe + 56 + k * 2U);
                if (ch == 0U) break;
                p->name[k] = (ch < 128U) ? (char)ch : '?';
            }
            p->name[k] = 0;
            out->part_count++;
        }
        found = 0;
        break;
    }

    bs->FreePool(handles);
    return found;
}

static const wpo_gpt_part *wpo_find_part(const wpo_disk_info *disk, const char *name)
{
    for (u32 i = 0; i < disk->part_count; i++) {
        if (wpo_streq(disk->parts[i].name, name))
            return &disk->parts[i];
    }
    return (const wpo_gpt_part *)0;
}

static i32 wpo_part_read(const wpo_disk_info *disk, const wpo_gpt_part *part, u64 byte_off, u32 len, u8 *dst)
{
    static u8 sec[512] __attribute__((aligned(64)));
    u64 max_bytes = (part->last_lba - part->first_lba + 1ULL) * 512ULL;
    if (byte_off + (u64)len > max_bytes)
        return -1;

    u32 pos = 0;
    while (pos < len) {
        u64 cur = byte_off + pos;
        u64 lba = part->first_lba + (cur >> 9);
        u32 off = (u32)(cur & 511ULL);
        u32 rem = len - pos;

        if (off == 0U && rem >= 512U) {
            u32 full_secs = rem >> 9;
            if (full_secs > 128U) full_secs = 128U;
            u32 chunk = full_secs << 9;
            if (EFI_ERROR(disk->bio->ReadBlocks(disk->bio, disk->media_id, lba, chunk, dst + pos)))
                return -2;
            pos += chunk;
        } else {
            if (EFI_ERROR(disk->bio->ReadBlocks(disk->bio, disk->media_id, lba, 512U, sec)))
                return -2;
            u32 take = 512U - off;
            if (take > rem) take = rem;
            wpo_memcpy(dst + pos, sec + off, take);
            pos += take;
        }
    }
    return 0;
}

typedef struct {
    const wpo_disk_info *disk;
    const wpo_gpt_part  *part;
    u32 block_size;
    u32 inodes_per_group;
    u32 inode_size;
    u32 bgdt_block;
} wpo_ext2_fs;

static i32 wpo_ext2_mount(const wpo_disk_info *disk, const wpo_gpt_part *part, wpo_ext2_fs *fs)
{
    static u8 sb[1024] __attribute__((aligned(64)));
    if (wpo_part_read(disk, part, 1024ULL, 1024U, sb) != 0)
        return -1;
    if (rd_u16le(sb + 56) != 0xEF53U)
        return -2;

    u32 log_bs = rd_u32le(sb + 24);
    if (log_bs > 4U) return -3;

    fs->disk             = disk;
    fs->part             = part;
    fs->block_size       = 1024U << log_bs;
    fs->inodes_per_group = rd_u32le(sb + 40);
    u32 rev              = rd_u32le(sb + 76);
    fs->inode_size       = (rev >= 1U) ? rd_u16le(sb + 88) : 128U;
    fs->bgdt_block       = (fs->block_size == 1024U) ? 2U : 1U;
    return 0;
}

static i32 wpo_ext2_read_inode(const wpo_ext2_fs *fs, u32 ino, u8 *inode_out)
{
    if (ino == 0U) return -1;
    u32 grp = (ino - 1U) / fs->inodes_per_group;
    u32 idx = (ino - 1U) % fs->inodes_per_group;
    u8 bgd[32];
    u64 bgd_off = (u64)fs->bgdt_block * (u64)fs->block_size + (u64)grp * 32ULL;
    if (wpo_part_read(fs->disk, fs->part, bgd_off, 32U, bgd) != 0)
        return -2;
    u32 itable_blk = rd_u32le(bgd + 8);
    u64 ino_off = (u64)itable_blk * (u64)fs->block_size + (u64)idx * (u64)fs->inode_size;
    return wpo_part_read(fs->disk, fs->part, ino_off, 128U, inode_out);
}

static i32 wpo_ext2_read_file_data(const wpo_ext2_fs *fs, const u8 *inode, u8 *dst, u32 max_len, u32 *actual_len)
{
    static u8 ind1[4096] __attribute__((aligned(64)));
    static u8 ind2[4096] __attribute__((aligned(64)));
    u32 size = rd_u32le(inode + 4);
    if (actual_len) *actual_len = size;
    if (size > max_len) return -1;
    if (size == 0U) return 0;

    u32 bs = fs->block_size;
    u32 ptrs_per_blk = bs >> 2;
    u32 written = 0;

    for (u32 i = 0; i < 12U && written < size; i++) {
        u32 blk = rd_u32le(inode + 40 + i * 4U);
        u32 take = size - written;
        if (take > bs) take = bs;
        if (blk == 0U) wpo_memzero(dst + written, take);
        else if (wpo_part_read(fs->disk, fs->part, (u64)blk * bs, take, dst + written) != 0) return -2;
        written += take;
    }

    u32 sib = rd_u32le(inode + 40 + 12U * 4U);
    if (written < size && sib != 0U) {
        if (wpo_part_read(fs->disk, fs->part, (u64)sib * bs, bs, ind1) != 0) return -3;
        for (u32 i = 0; i < ptrs_per_blk && written < size; i++) {
            u32 blk = rd_u32le(ind1 + i * 4U);
            u32 take = size - written;
            if (take > bs) take = bs;
            if (blk == 0U) wpo_memzero(dst + written, take);
            else if (wpo_part_read(fs->disk, fs->part, (u64)blk * bs, take, dst + written) != 0) return -4;
            written += take;
        }
    }

    u32 dib = rd_u32le(inode + 40 + 13U * 4U);
    if (written < size && dib != 0U) {
        if (wpo_part_read(fs->disk, fs->part, (u64)dib * bs, bs, ind2) != 0) return -5;
        for (u32 j = 0; j < ptrs_per_blk && written < size; j++) {
            u32 l1 = rd_u32le(ind2 + j * 4U);
            if (l1 == 0U) {
                u32 skip = ptrs_per_blk * bs;
                if (skip > size - written) skip = size - written;
                wpo_memzero(dst + written, skip);
                written += skip;
                continue;
            }
            if (wpo_part_read(fs->disk, fs->part, (u64)l1 * bs, bs, ind1) != 0) return -6;
            for (u32 i = 0; i < ptrs_per_blk && written < size; i++) {
                u32 blk = rd_u32le(ind1 + i * 4U);
                u32 take = size - written;
                if (take > bs) take = bs;
                if (blk == 0U) wpo_memzero(dst + written, take);
                else if (wpo_part_read(fs->disk, fs->part, (u64)blk * bs, take, dst + written) != 0) return -7;
                written += take;
            }
        }
    }

    return (written == size) ? 0 : -8;
}

static u32 wpo_ext2_lookup_path(const wpo_ext2_fs *fs, const char *path)
{
    static u8 dir_buf[16384] __attribute__((aligned(64)));
    u8 inode[128];
    u32 cur_ino = 2U;

    const char *p = path;
    while (*p == '/') p++;

    while (*p) {
        char seg[64];
        u32 slen = 0;
        while (*p && *p != '/' && slen + 1U < sizeof(seg))
            seg[slen++] = *p++;
        seg[slen] = 0;
        while (*p == '/') p++;
        if (slen == 0U) break;

        if (wpo_ext2_read_inode(fs, cur_ino, inode) != 0)
            return 0U;
        u32 dir_sz = 0;
        if (wpo_ext2_read_file_data(fs, inode, dir_buf, sizeof(dir_buf), &dir_sz) != 0)
            return 0U;

        u32 next_ino = 0;
        u32 off = 0;
        while (off + 8U <= dir_sz) {
            u32 d_ino    = rd_u32le(dir_buf + off);
            u16 d_reclen = rd_u16le(dir_buf + off + 4);
            u8  d_nlen   = dir_buf[off + 6];
            if (d_reclen < 8U) break;
            if (d_ino != 0U && d_nlen == slen && wpo_streq_n(seg, (const char *)(dir_buf + off + 8), slen)) {
                next_ino = d_ino;
                break;
            }
            off += d_reclen;
        }
        if (next_ino == 0U) return 0U;
        cur_ino = next_ino;
    }
    return cur_ino;
}

static i32 wpo_ext2_file_size(const wpo_ext2_fs *fs, const char *path, u32 *out_size)
{
    u32 ino = wpo_ext2_lookup_path(fs, path);
    if (ino == 0U) return -1;
    u8 inode[128];
    if (wpo_ext2_read_inode(fs, ino, inode) != 0) return -2;
    if (out_size) *out_size = rd_u32le(inode + 4);
    return 0;
}

static i32 wpo_ext2_read_file(const wpo_ext2_fs *fs, const char *path, u8 *dst, u32 max_len, u32 *out_size)
{
    u32 ino = wpo_ext2_lookup_path(fs, path);
    if (ino == 0U) return -1;
    u8 inode[128];
    if (wpo_ext2_read_inode(fs, ino, inode) != 0) return -2;
    return wpo_ext2_read_file_data(fs, inode, dst, max_len, out_size);
}

#endif /* WPO_DISK_EXT2_H */
