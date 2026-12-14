/*
 * GBA Doom AI Edition: uncompressed graphics for the GBA renderer.
 *
 * The rp2040 WHD stores graphics Huffman-compressed, which is far too slow to decode on a 16 MHz GBA.
 * Cartridge ROM is memory-mapped and large (32 MB), so the GBA build also embeds this "GBAG" blob of
 * plain graphics that the classic Doom renderer can read in place, numbered exactly as the game sees them:
 *
 *   header      'GBAG', version, counts, table offsets (all little-endian uint32)
 *   textures    numtextures offsets -> { u16 width, u16 height, u16 widthmask, u16 flags, u32 colofs[width] }
 *               colofs[x] is the blob offset of column x's pixels, exactly what vanilla R_GetColumn returns:
 *               columns covered by one patch point 3 bytes into that patch's first post (so a texture taller
 *               than its patch reads on through the patch data like vanilla, "tutti-frutti" included); columns
 *               covered by several patches point at a composited run of `height` bytes.
 *   patches     every patch used by a texture, as the raw vanilla patch_t lump
 *   flats       numflats offsets -> 4096 raw bytes (vanilla flat numbering: lumps between F_START and F_END)
 *   sprites     numsprites offsets -> raw vanilla patch_t (lumps between S_START and S_END)
 *   colormap    the COLORMAP lump
 *   lumps       numlumps x { char name[8], u32 offset }: every patch-shaped lump (status bar, menus, fullscreen
 *               pictures...) by WAD lump number; offset 0 means not stored
 *   anims       numanims x { u8 istexture, u8 speed, u16 numpics, u16 basepic, u16 pic[numpics] } (each padded to
 *               4 bytes): vanilla P_InitPicAnims's animations, in vanilla order. basepic is the vanilla number of
 *               the first picture (it sets the animation phase) and pic[] lists the game's numbers for vanilla
 *               numbers basepic..basepic+numpics-1, so an animation runs through whatever textures sit between
 *               its first and last one in TEXTURE1/2 order, as vanilla does (Plutonia and TNT rely on this)
 *
 * Texture numbers follow whd_gen's reindexing (special textures first), so the blob is written by whd_gen
 * itself, from a copy of the WAD taken before any lump is converted.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <cstdio>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include "wad.h"

#define GBAG_VERSION 2

namespace {
struct blob {
    std::vector<uint8_t> d;
    size_t pos() const { return d.size(); }
    void align4() { while (d.size() & 3) d.push_back(0); }
    void u16(uint32_t v) { d.push_back(v & 0xff); d.push_back((v >> 8) & 0xff); }
    void u32(uint32_t v) { u16(v & 0xffff); u16(v >> 16); }
    void put32(size_t at, uint32_t v) { for (int i = 0; i < 4; i++) d[at + i] = (v >> (8 * i)) & 0xff; }
    void bytes(const std::vector<uint8_t> &v) { d.insert(d.end(), v.begin(), v.end()); }
};

int rd16(const std::vector<uint8_t> &v, size_t o) { return (int16_t)(v.at(o) | (v.at(o + 1) << 8)); }
int rd32(const std::vector<uint8_t> &v, size_t o) { return (int)(v.at(o) | (v.at(o + 1) << 8) | (v.at(o + 2) << 16) | ((uint32_t)v.at(o + 3) << 24)); }

struct patch_ref { int originx, originy, lumpnum; };
struct tex_def { std::string name; int width, height; std::vector<patch_ref> patches; };

std::vector<tex_def> read_texture_defs(wad &w) {
    lump pnames;
    if (!w.get_lump("pnames", pnames)) throw std::runtime_error("gba_gfx: no PNAMES");
    int npn = rd32(pnames.data, 0);
    std::vector<int> pn_lump(npn);
    for (int i = 0; i < npn; i++) pn_lump[i] = w.get_lump_index(wad::wad_string((const char *)pnames.data.data() + 4 + i * 8));
    std::vector<tex_def> defs;
    for (const char *tl : {"texture1", "texture2"}) {
        lump t;
        if (!w.get_lump(tl, t)) continue;
        int n = rd32(t.data, 0);
        for (int i = 0; i < n; i++) {
            int off = rd32(t.data, 4 + i * 4);
            tex_def def;
            def.name = to_lower(wad::wad_string((const char *)t.data.data() + off));
            def.width = rd16(t.data, off + 12);
            def.height = rd16(t.data, off + 14);
            int pc = rd16(t.data, off + 20);
            for (int p = 0; p < pc; p++) {
                size_t po = off + 22 + p * 10;
                int pnum = rd16(t.data, po + 4);
                def.patches.push_back({rd16(t.data, po), rd16(t.data, po + 2),
                                       pnum >= 0 && pnum < npn ? pn_lump[pnum] : -1});
            }
            defs.push_back(def);
        }
    }
    return defs;
}

// Draw one patch column into a composite column like vanilla R_DrawColumnInCache.
void draw_column_in_cache(const std::vector<uint8_t> &patch, size_t colofs, uint8_t *cache, int originy, int cacheheight) {
    for (size_t p = colofs; p < patch.size() && patch[p] != 0xff;) {
        int count = patch.at(p + 1);
        int position = originy + patch[p];
        int src = (int)p + 3;
        if (position < 0) { count += position; src -= position; position = 0; }
        if (position + count > cacheheight) count = cacheheight - position;
        for (int i = 0; i < count; i++) cache[position + i] = patch.at(src + i);
        p += patch[p + 1] + 4;
    }
}
}

// tex_numbers: texture name (lower case) -> the game's texture number
void write_gba_gfx(wad &orig, const std::map<std::string, int> &tex_numbers, int numtextures, const char *filename) {
    blob b;
    for (int i = 0; i < 16; i++) b.u32(0); // header, filled in below

    // --- patches used by textures, stored once each, raw ---
    auto defs = read_texture_defs(orig);
    std::map<int, uint32_t> patch_offset;
    auto store_patch = [&](int lumpnum) -> uint32_t {
        auto it = patch_offset.find(lumpnum);
        if (it != patch_offset.end()) return it->second;
        lump l;
        uint32_t off = 0;
        if (lumpnum >= 0 && orig.get_lump(lumpnum, l)) {
            b.align4();
            off = (uint32_t)b.pos();
            b.bytes(l.data);
        }
        patch_offset[lumpnum] = off;
        return off;
    };

    // --- textures ---
    std::vector<uint32_t> tex_rec(numtextures, 0);
    int composite_cols = 0, single_cols = 0;
    for (auto &def : defs) {
        auto it = tex_numbers.find(def.name);
        if (it == tex_numbers.end() || it->second >= numtextures) continue;
        int w = def.width, h = def.height;
        // R_GenerateLookup: count patches per column, remember the last one
        std::vector<int> count(w, 0), col_lump(w, -1);
        std::vector<int> col_ofs(w, 0);
        std::vector<lump> plumps(def.patches.size());
        for (size_t p = 0; p < def.patches.size(); p++) {
            auto &pr = def.patches[p];
            if (pr.lumpnum < 0 || !orig.get_lump(pr.lumpnum, plumps[p])) continue;
            int pw = rd16(plumps[p].data, 0);
            int x1 = pr.originx, x2 = x1 + pw;
            for (int x = std::max(x1, 0); x < std::min(x2, w); x++) {
                count[x]++;
                col_lump[x] = pr.lumpnum;
                col_ofs[x] = rd32(plumps[p].data, 8 + 4 * (x - x1)) + 3;
            }
        }
        std::vector<uint32_t> colofs(w, 0);
        for (int x = 0; x < w; x++) {
            if (count[x] == 1) {
                colofs[x] = store_patch(col_lump[x]) + col_ofs[x];
                single_cols++;
            }
        }
        // composite the multi-patch (and patchless) columns, R_GenerateComposite style
        for (int x = 0; x < w; x++) {
            if (count[x] == 1) continue;
            std::vector<uint8_t> cache(h, 0);
            for (size_t p = 0; p < def.patches.size(); p++) {
                auto &pr = def.patches[p];
                if (plumps[p].data.empty()) continue;
                int pw = rd16(plumps[p].data, 0);
                if (x < pr.originx || x >= pr.originx + pw) continue;
                draw_column_in_cache(plumps[p].data, rd32(plumps[p].data, 8 + 4 * (x - pr.originx)), cache.data(), pr.originy, h);
            }
            colofs[x] = (uint32_t)b.pos();
            b.bytes(cache);
            composite_cols++;
        }
        b.align4();
        int mask = 1;
        while (mask * 2 <= w) mask <<= 1;
        tex_rec[it->second] = (uint32_t)b.pos();
        b.u16(w); b.u16(h); b.u16(mask - 1); b.u16(0);
        for (int x = 0; x < w; x++) b.u32(colofs[x]);
    }
    b.align4();
    uint32_t tex_table = (uint32_t)b.pos();
    for (auto o : tex_rec) b.u32(o);

    // --- flats and sprites: raw lumps between markers ---
    auto raw_range = [&](const char *start, const char *end, int &n) -> uint32_t {
        int s = orig.get_lump_index(start), e = orig.get_lump_index(end);
        if (s < 0 || e < 0) throw std::runtime_error(std::string("gba_gfx: missing ") + start);
        n = e - s - 1;
        std::vector<uint32_t> offs(n, 0);
        for (int i = 0; i < n; i++) {
            lump l;
            if (orig.get_lump(s + 1 + i, l)) {
                b.align4();
                offs[i] = (uint32_t)b.pos();
                b.bytes(l.data);
            }
        }
        b.align4();
        uint32_t table = (uint32_t)b.pos();
        for (auto o : offs) b.u32(o);
        return table;
    };
    int numflats = 0, numsprites = 0;
    uint32_t flat_table = raw_range("f_start", "f_end", numflats);
    uint32_t sprite_table = raw_range("s_start", "s_end", numsprites);

    lump cm;
    if (!orig.get_lump("colormap", cm)) throw std::runtime_error("gba_gfx: no COLORMAP");
    b.align4();
    uint32_t colormap = (uint32_t)b.pos();
    b.bytes(cm.data);

    // --- every lump that looks like a vanilla patch (2D graphics: status bar, menus, fullscreen pictures),
    //     by WAD lump number, with its name so the game can check the numbering matches the WHD ---
    std::map<int, uint32_t> sprite_offsets;
    {
        int s0 = orig.get_lump_index("s_start");
        const uint32_t *st = (const uint32_t *)(b.d.data() + sprite_table);
        for (int i = 0; i < numsprites; i++) sprite_offsets[s0 + 1 + i] = st[i];
    }
    int numlumps = 0;
    for (auto &e : orig.get_lumps()) numlumps = std::max(numlumps, e.first + 1);
    std::vector<uint32_t> lump_offs(numlumps, 0);
    int npatch = 0;
    for (int i = 0; i < numlumps; i++) {
        lump l;
        if (!orig.get_lump(i, l)) continue;
        auto so = sprite_offsets.find(i);
        if (so != sprite_offsets.end()) { lump_offs[i] = so->second; continue; }
        auto po = patch_offset.find(i);
        if (po != patch_offset.end() && po->second) { lump_offs[i] = po->second; continue; }
        const auto &d = l.data;
        if (d.size() < 12) continue;
        int w = rd16(d, 0), h = rd16(d, 2);
        if (w <= 0 || w > 320 || h <= 0 || h > 256 || d.size() < 8 + 4 * (size_t)w) continue;
        bool ok = true;
        for (int x = 0; x < w && ok; x++) {
            uint32_t co = (uint32_t)rd32(d, 8 + 4 * x);
            if (co < 8 + 4 * (uint32_t)w || co >= d.size()) ok = false;
        }
        if (!ok) continue;
        b.align4();
        lump_offs[i] = (uint32_t)b.pos();
        b.bytes(d);
        npatch++;
    }
    b.align4();
    uint32_t lump_table = (uint32_t)b.pos();
    for (int i = 0; i < numlumps; i++) {
        lump l;
        std::string name = orig.get_lump(i, l) ? to_upper(l.name) : std::string();
        for (int c = 0; c < 8; c++) b.d.push_back(c < (int)name.size() ? (uint8_t)name[c] : 0);
        b.u32(lump_offs[i]);
    }
    printf("GBA gfx: %d other patch lumps stored, lump table of %d\n", npatch, numlumps);

    // --- animated flats and textures, P_InitPicAnims style (Chocolate Doom's animdefs order) ---
    static const struct { bool istexture; const char *end, *start; int speed; } animdefs[] = {
        {false, "nukage3", "nukage1", 8}, {false, "fwater4", "fwater1", 8}, {false, "swater4", "swater1", 8},
        {false, "lava4", "lava1", 8}, {false, "blood3", "blood1", 8},
        {false, "rrock08", "rrock05", 8}, {false, "slime04", "slime01", 8}, {false, "slime08", "slime05", 8},
        {false, "slime12", "slime09", 8},
        {true, "blodgr4", "blodgr1", 8}, {true, "sladrip3", "sladrip1", 8}, {true, "blodrip4", "blodrip1", 8},
        {true, "firewall", "firewala", 8}, {true, "gstfont3", "gstfont1", 8}, {true, "firelava", "firelav3", 8},
        {true, "firemag3", "firemag1", 8}, {true, "fireblu2", "fireblu1", 8}, {true, "rockred3", "rockred1", 8},
        {true, "bfall4", "bfall1", 8}, {true, "sfall4", "sfall1", 8}, {true, "wfall4", "wfall1", 8},
        {true, "dbrain4", "dbrain1", 8},
    };
    b.align4();
    uint32_t anim_table = (uint32_t)b.pos();
    int numanims = 0;
    int fstart = orig.get_lump_index("f_start");
    auto vanilla_tex = [&](const char *name) {
        for (size_t i = 0; i < defs.size(); i++) if (defs[i].name == name) return (int)i;
        return -1;
    };
    for (auto &a : animdefs) {
        int base, last;
        if (a.istexture) {
            base = vanilla_tex(a.start);
            if (base < 0) continue; // different episode / game
            last = vanilla_tex(a.end);
            if (last < 0) throw std::runtime_error(std::string("gba_gfx: R_TextureNumForName: ") + a.end + " not found");
        } else {
            int sl = orig.get_lump_index(a.start);
            if (sl < 0) continue;
            int el = orig.get_lump_index(a.end);
            if (el < 0) throw std::runtime_error(std::string("gba_gfx: R_FlatNumForName: ") + a.end + " not found");
            base = sl - fstart - 1;
            last = el - fstart - 1;
        }
        int numpics = last - base + 1;
        if (numpics < 2) throw std::runtime_error(std::string("gba_gfx: P_InitPicAnims: bad cycle from ") + a.start + " to " + a.end);
        b.d.push_back(a.istexture);
        b.d.push_back(a.speed);
        b.u16(numpics);
        b.u16(base);
        for (int k = 0; k < numpics; k++) {
            int pic = base + k;
            if (a.istexture) {
                auto it = tex_numbers.find(defs[pic].name);
                if (it == tex_numbers.end()) throw std::runtime_error("gba_gfx: animated texture missing from index");
                pic = it->second;
            }
            b.u16(pic);
        }
        b.align4();
        if (numpics > 4)
            printf("GBA gfx: animation %s..%s runs through %d pictures\n", a.start, a.end, numpics);
        numanims++;
    }

    b.put32(0, 'G' | ('B' << 8) | ('A' << 16) | ('G' << 24));
    b.put32(4, GBAG_VERSION);
    b.put32(8, numtextures);
    b.put32(12, tex_table);
    b.put32(16, numflats);
    b.put32(20, flat_table);
    b.put32(24, numsprites);
    b.put32(28, sprite_table);
    b.put32(32, colormap);
    b.put32(36, (uint32_t)b.d.size());
    b.put32(40, numlumps);
    b.put32(44, lump_table);
    b.put32(48, numanims);
    b.put32(52, anim_table);

    FILE *f = fopen(filename, "wb");
    if (!f) throw std::runtime_error(std::string("gba_gfx: cannot write ") + filename);
    fwrite(b.d.data(), 1, b.d.size(), f);
    fclose(f);
    printf("GBA gfx: %d textures (%d single-patch, %d composite columns), %d patches, %d flats, %d sprites, %d bytes -> %s\n",
           numtextures, single_cols, composite_cols, (int)patch_offset.size(), numflats, numsprites, (int)b.d.size(), filename);
}
