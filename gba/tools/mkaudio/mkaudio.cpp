/*
 * GBA Doom AI Edition: offline audio converter.
 *
 *   mkaudio out.snd patchdir iwad.wad [pwad.wad ...] [-spf N] [-all]
 *
 * -spf: output samples per video frame (default 224 = 13379 Hz; 304 = 18157 Hz costs ~35% more mixing).
 * -all: keep every instrument, not just the ones the songs use.
 *
 * Writes the "GBAS" blob the GBA sound code reads in place from ROM:
 *   - sound effects (DS*): DMX padding stripped like Chocolate Doom, band-limited resampled offline to the
 *     GBA output rate, stored as signed 8-bit, so the mixer plays them at exactly one sample per output sample
 *   - music (D_*): the raw MUS lumps; the GBA parses MUS itself the way Chocolate's mus2mid + Timidity do
 *   - instruments: GUS patches mapped by the WAD's DMXGUS lump exactly as Chocolate Doom's gusconf.c does
 *     (gus_ram_kb 1024), loaded the way SDL_mixer's Timidity loads them (instrum.c): loop/envelope stripping
 *     rules, reversed samples, per-sample volume normalisation (ADJUST_SAMPLE_VOLUMES), drums with fixed
 *     notes. Ping-pong loops are unrolled into forward loops. Only instruments some song can play are kept.
 *
 * Layout (little-endian, every table 4-byte aligned):
 *   header  'GBAS', version, samples_per_frame, rate_hz, numsfx, sfx_table, nummus, mus_table,
 *           numinst, inst_table, prog_map, sine_table, vol_table, bend_fine, bend_coarse, 0
 *   sfx/mus tables: { char name[8]; u32 offset; u32 length; }
 *   inst_table: numinst x u32 offset -> { u8 numsamples, u8 drum, u8 note_to_use, u8 0, sample[numsamples] }
 *   sample (52 bytes): u32 data, data_length, loop_start, loop_end (12-bit fixed point, Timidity's
 *           FRACTION_BITS), u32 low_freq, high_freq, root_freq (Hz * 1000), u16 sample_rate, u8 panning, u8 modes,
 *           u8 envelope_rate[6], envelope_offset[6], tremolo sweep/rate/depth, vibrato sweep/rate/depth, u16 0
 *           data: signed 8-bit, peak-normalised; two guard bytes after the end
 *   prog_map: 256 x s16 instrument index (-1 none): 0-127 melodic programs, 128+35..128+81 drum keys
 *   sine_table: 1024 x s16, sin(2 pi i / 1024) * 32767 (Timidity's timi_sine)
 *   vol_table: 128 x u32, Timidity's vol_table (2^((i/127 - 1) * 6)) in 16.16 fixed point
 *   bend_fine: 256 x u32, 2^(i / 3072) in 2.30; bend_coarse: 128 x u32, 2^(i / 12) in 16.16
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#define GBAS_VERSION 1

static std::string upper(std::string s) { for (auto &c : s) c = (char)toupper((unsigned char)c); return s; }

struct Wad { std::map<std::string, std::vector<uint8_t>> lumps; std::vector<std::string> order; };

static void read_wad(const char *path, Wad &w) {
    FILE *f = fopen(path, "rb");
    if (!f) throw std::runtime_error(std::string("cannot open ") + path);
    std::vector<uint8_t> d;
    uint8_t buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    if (d.size() < 12 || (memcmp(d.data(), "IWAD", 4) && memcmp(d.data(), "PWAD", 4)))
        throw std::runtime_error(std::string(path) + ": not a WAD");
    auto rd32 = [&](size_t o) { return (uint32_t)(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | (uint32_t)d[o + 3] << 24); };
    uint32_t num = rd32(4), dir = rd32(8);
    for (uint32_t i = 0; i < num; i++) {
        size_t e = dir + 16 * i;
        uint32_t pos = rd32(e), size = rd32(e + 4);
        char name[9] = {0};
        memcpy(name, &d[e + 8], 8);
        std::string nm = upper(name);
        if (!w.lumps.count(nm)) w.order.push_back(nm);
        w.lumps[nm] = std::vector<uint8_t>(d.begin() + pos, d.begin() + pos + size);   // later WADs replace
    }
}

struct Blob {
    std::vector<uint8_t> d;
    size_t pos() const { return d.size(); }
    void align4() { while (d.size() & 3) d.push_back(0); }
    void u8(uint32_t v) { d.push_back((uint8_t)v); }
    void u16(uint32_t v) { u8(v); u8(v >> 8); }
    void u32(uint32_t v) { u16(v & 0xffff); u16(v >> 16); }
    void put32(size_t at, uint32_t v) { for (int i = 0; i < 4; i++) d[at + i] = (uint8_t)(v >> (8 * i)); }
    void name8(const std::string &s) { for (int i = 0; i < 8; i++) u8(i < (int)s.size() ? s[i] : 0); }
};

// ---------------------------------------------------------------- sound effects

// Band-limited resampling (Kaiser-windowed sinc), cutoff at the lower Nyquist.
static std::vector<double> resample(const std::vector<double> &in, double rin, double rout) {
    double ratio = rout / rin, fc = std::min(1.0, ratio) * 0.97;   // cutoff relative to the input Nyquist
    const int taps = 24;                                          // half width in input samples (scaled)
    double hw = taps / std::min(1.0, ratio) / 1.0;
    auto bessel0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; k++) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
    const double beta = 8.0, ib = 1.0 / bessel0(beta);
    size_t nout = (size_t)floor(in.size() * ratio + 0.5);
    std::vector<double> out(nout);
    for (size_t j = 0; j < nout; j++) {
        double x = j / ratio;
        int lo = (int)ceil(x - hw), hi = (int)floor(x + hw);
        double acc = 0;
        for (int i = lo; i <= hi; i++) {
            if (i < 0 || i >= (int)in.size()) continue;
            double t = x - i, s = fc * t;
            double sinc = fabs(s) < 1e-9 ? 1.0 : sin(M_PI * s) / (M_PI * s);
            double r = t / hw;
            double win = fabs(r) >= 1 ? 0 : bessel0(beta * sqrt(1 - r * r)) * ib;
            acc += in[i] * fc * sinc * win;
        }
        out[j] = acc;
    }
    return out;
}

// ---------------------------------------------------------------- GUS patches (Timidity instrum.c rules)

enum { MODES_16BIT = 1, MODES_UNSIGNED = 2, MODES_LOOPING = 4, MODES_PINGPONG = 8, MODES_REVERSE = 16,
       MODES_SUSTAIN = 32, MODES_ENVELOPE = 64 };
#define FRACTION_BITS 12

struct Sample {
    std::vector<int16_t> data;          // 16-bit, as Timidity holds it
    int32_t loop_start, loop_end, data_length;   // fixed point
    int32_t low_freq, high_freq, root_freq;
    int sample_rate, panning, modes;
    uint8_t env[12], trem[3], vib[3];
};
struct Instrument { std::vector<Sample> samples; bool drum; int note; };

static bool load_patch(const std::string &path, bool drum, int note, Instrument &ip) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> d; uint8_t buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) d.insert(d.end(), buf, buf + n);
    fclose(f);
    if (d.size() < 239 || (memcmp(d.data(), "GF1PATCH110\0ID#000002", 22) && memcmp(d.data(), "GF1PATCH100\0ID#000002", 22)))
        throw std::runtime_error(path + ": not a GUS patch");
    if (d[82] > 1 || d[151] > 1) throw std::runtime_error(path + ": unsupported instrument/layer count");
    int nsamples = d[198];
    size_t p = 239;
    auto rd8 = [&]() { if (p >= d.size()) throw std::runtime_error(path + ": truncated"); return d[p++]; };
    auto rd16 = [&]() { int v = rd8(); return v | rd8() << 8; };
    auto rd32 = [&]() { uint32_t v = rd16(); return (int32_t)(v | (uint32_t)rd16() << 16); };
    int strip_loop = drum ? 1 : -1, strip_env = drum ? 1 : -1;
    ip.drum = drum; ip.note = note;
    for (int i = 0; i < nsamples; i++) {
        Sample s{};
        p += 7;
        int fractions = rd8();
        s.data_length = rd32(); s.loop_start = rd32(); s.loop_end = rd32();
        s.sample_rate = rd16();
        s.low_freq = rd32(); s.high_freq = rd32(); s.root_freq = rd32();
        p += 2;
        int pan = (int8_t)rd8();
        s.panning = (pan * 8 + 4) & 0x7f;
        uint8_t tmp[18];
        for (int k = 0; k < 18; k++) tmp[k] = rd8();
        if (!tmp[13] || !tmp[14]) s.trem[0] = s.trem[1] = s.trem[2] = 0;
        else { s.trem[0] = tmp[12]; s.trem[1] = tmp[13]; s.trem[2] = tmp[14]; }
        if (!tmp[16] || !tmp[17]) s.vib[0] = s.vib[1] = s.vib[2] = 0;
        else { s.vib[0] = tmp[15]; s.vib[1] = tmp[16]; s.vib[2] = tmp[17]; }
        s.modes = rd8();
        p += 40;
        if (s.modes & MODES_LOOPING) s.modes |= MODES_SUSTAIN;
        if (strip_loop == 1) s.modes &= ~(MODES_SUSTAIN | MODES_LOOPING | MODES_PINGPONG | MODES_REVERSE);
        if (strip_env == 1) s.modes &= ~MODES_ENVELOPE;
        else if (strip_env != 0) {
            if (!(s.modes & (MODES_LOOPING | MODES_PINGPONG | MODES_REVERSE))) s.modes &= ~(MODES_SUSTAIN | MODES_ENVELOPE);
            else if (!memcmp(tmp, "??????", 6) || tmp[11] >= 100) s.modes &= ~MODES_ENVELOPE;
            else if (!(s.modes & MODES_SUSTAIN)) s.modes &= ~MODES_ENVELOPE;
        }
        memcpy(s.env, tmp, 12);
        // sample data -> 16 bit signed
        int bytes = s.data_length;
        if (p + bytes > d.size()) throw std::runtime_error(path + ": truncated sample");
        std::vector<int16_t> v;
        if (s.modes & MODES_16BIT) {
            for (int k = 0; k + 1 < bytes; k += 2) v.push_back((int16_t)(d[p + k] | d[p + k + 1] << 8));
        } else {
            for (int k = 0; k < bytes; k++) v.push_back((int16_t)(d[p + k] << 8));
            s.data_length *= 2; s.loop_start *= 2; s.loop_end *= 2;
        }
        p += bytes;
        if (s.modes & MODES_UNSIGNED) for (auto &x : v) x = (int16_t)((uint16_t)x ^ 0x8000);
        if (s.modes & MODES_REVERSE) {
            std::vector<int16_t> r(v.rbegin(), v.rend());
            // Timidity reverses data[0 .. data_length/2] (inclusive, so its zeroed guard sample comes first)
            r.insert(r.begin(), 0); r.pop_back();
            v = r;
            int32_t t = s.loop_start;
            s.loop_start = s.data_length - s.loop_end;
            s.loop_end = s.data_length - t;
            s.modes &= ~MODES_REVERSE;
            s.modes |= MODES_LOOPING;
        }
        s.data_length /= 2; s.loop_start /= 2; s.loop_end /= 2;
        s.data_length <<= FRACTION_BITS; s.loop_start <<= FRACTION_BITS; s.loop_end <<= FRACTION_BITS;
        s.loop_start |= (fractions & 0x0F) << (FRACTION_BITS - 4);
        s.loop_end |= ((fractions >> 4) & 0x0F) << (FRACTION_BITS - 4);
        s.data = v;
        ip.samples.push_back(s);
    }
    return true;
}

// Unrolls a ping-pong loop [ls, le) into a forward loop over [ls, le + (le - ls)).
static void unroll_pingpong(Sample &s) {
    int ls = s.loop_start >> FRACTION_BITS, le = s.loop_end >> FRACTION_BITS;
    if (le <= ls + 1 || le > (int)s.data.size()) { s.modes &= ~MODES_PINGPONG; return; }
    std::vector<int16_t> v(s.data.begin(), s.data.begin() + le);
    for (int k = le - 1; k > ls; k--) v.push_back(s.data[k]);
    int newle = (int)v.size();
    // keep the tail after the loop (played after note-off when the loop is left)
    v.insert(v.end(), s.data.begin() + le, s.data.end());
    s.data = v;
    s.loop_start = ls << FRACTION_BITS;
    s.loop_end = newle << FRACTION_BITS;
    s.data_length = (int32_t)s.data.size() << FRACTION_BITS;
    s.modes &= ~MODES_PINGPONG;
}

// ---------------------------------------------------------------- DMXGUS -> instrument mapping (gusconf.c)

static std::map<int, std::string> parse_dmxgus(const std::vector<uint8_t> &lump) {
    std::string text(lump.begin(), lump.end());
    const int idx = 4;   // gus_ram_kb 1024
    std::vector<std::string> names; std::vector<int> used; std::map<int, int> mapping;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        start = nl == std::string::npos ? text.size() + 1 : nl + 1;
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        std::vector<std::string> f;
        size_t a = 0;
        while (true) {
            size_t c = line.find(',', a);
            std::string fld = line.substr(a, c == std::string::npos ? std::string::npos : c - a);
            size_t b = fld.find_first_not_of(" \t\r"), e = fld.find_last_not_of(" \t\r");
            f.push_back(b == std::string::npos ? "" : fld.substr(b, e - b + 1));
            if (c == std::string::npos || f.size() == 6) break;
            a = c + 1;
        }
        if (f.size() < 6) continue;
        int iid = atoi(f[0].c_str());
        if ((iid >= 128 && iid < 128 + 35) || iid > 128 + 81) continue;
        int mid = atoi(f[idx].c_str());
        size_t i = 0;
        while (i < used.size() && used[i] != mid) i++;
        if (i == used.size()) { names.push_back(f[5]); used.push_back(mid); }   // DMX names the group by its first entry
        mapping[iid] = (int)i;
    }
    std::map<int, std::string> out;
    for (auto &m : mapping) out[m.first] = names[m.second];
    return out;
}

// Which programs / drum keys some song can play (Timidity: channel program defaults to 0 after every start).
static void scan_mus(const std::vector<uint8_t> &m, std::set<int> &progs, std::set<int> &drums) {
    if (m.size() < 16 || memcmp(m.data(), "MUS\x1a", 4)) return;
    size_t p = m[6] | m[7] << 8;
    int prog[16] = {0};
    while (p < m.size()) {
        int ev = m[p++], ch = ev & 15, type = (ev >> 4) & 7;
        if (p >= m.size()) break;
        if (type == 0 || type == 2) p++;
        else if (type == 1) {
            int key = m[p++];
            if (key & 0x80) p++;
            if (ch == 15) drums.insert(key & 0x7f); else progs.insert(prog[ch]);
        } else if (type == 3) p++;
        else if (type == 4) { int c = m[p++], v = m[p++]; if (c == 0) prog[ch] = v & 0x7f; }
        else if (type == 6) break;
        else return;
        if (ev & 0x80) { while (p < m.size() && (m[p++] & 0x80)) {} }
    }
}

int main(int argc, char **argv) {
    try {
        int spf = 224;   // samples per frame (a multiple of 16 that divides 280896, at most 352): 224 -> 13379 Hz
        bool all = false;   // -all: keep every mapped instrument (for tests), not just those the songs use
        std::vector<const char *> args;
        for (int i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "-spf") && i + 1 < argc) spf = atoi(argv[++i]);
            else if (!strcmp(argv[i], "-all")) all = true;
            else args.push_back(argv[i]);
        }
        if (args.size() < 3) { fprintf(stderr, "usage: mkaudio out.snd patchdir iwad.wad [pwad.wad ...] [-spf N] [-all]\n"); return 1; }
        if (280896 % spf) throw std::runtime_error("samples per frame must divide 280896");
        double rate = 16777216.0 * spf / 280896.0;
        Wad w;
        for (size_t i = 2; i < args.size(); i++) read_wad(args[i], w);
        std::string patchdir = args[1];

        Blob b;
        for (int i = 0; i < 16; i++) b.u32(0);

        // --- sound effects
        std::vector<std::pair<std::string, std::pair<uint32_t, uint32_t>>> sfx;
        size_t sfx_bytes = 0;
        for (auto &name : w.order) {
            if (name.compare(0, 2, "DS")) continue;
            auto &l = w.lumps[name];
            if (l.size() < 8 || l[0] != 3 || l[1] != 0) continue;
            int srate = l[2] | l[3] << 8;
            uint32_t len = l[4] | l[5] << 8 | l[6] << 16 | (uint32_t)l[7] << 24;
            if (len > l.size() - 8 || len <= 48) continue;    // Chocolate's CacheSFX checks
            std::vector<double> in;
            for (uint32_t k = 16; k < len - 16; k++) in.push_back((l[8 + k] - 128) / 128.0);   // skip DMX padding
            std::vector<double> out = srate ? resample(in, srate, rate) : in;
            uint32_t off = (uint32_t)b.pos();
            for (double x : out) {
                int v = (int)lrint(x * 128.0);
                b.u8((uint32_t)(std::max(-128, std::min(127, v)) & 0xff));
            }
            b.u8(0); b.u8(0);
            b.align4();
            sfx.push_back({name.substr(2), {off, (uint32_t)out.size()}});
            sfx_bytes += out.size();
        }
        uint32_t sfx_table = (uint32_t)b.pos();
        for (auto &s : sfx) { b.name8(s.first); b.u32(s.second.first); b.u32(s.second.second); }

        // --- music
        std::set<int> progs, drums;
        std::vector<std::pair<std::string, std::pair<uint32_t, uint32_t>>> mus;
        for (auto &name : w.order) {
            if (name.compare(0, 2, "D_")) continue;
            auto &l = w.lumps[name];
            if (l.size() < 16 || memcmp(l.data(), "MUS\x1a", 4)) continue;
            scan_mus(l, progs, drums);
            uint32_t off = (uint32_t)b.pos();
            b.d.insert(b.d.end(), l.begin(), l.end());
            b.align4();
            mus.push_back({name.substr(2), {off, (uint32_t)l.size()}});
        }
        uint32_t mus_table = (uint32_t)b.pos();
        for (auto &m : mus) { b.name8(m.first); b.u32(m.second.first); b.u32(m.second.second); }

        // --- instruments
        std::map<int, std::string> map;
        if (w.lumps.count("DMXGUS")) map = parse_dmxgus(w.lumps["DMXGUS"]);
        else if (w.lumps.count("DMXGUSC")) map = parse_dmxgus(w.lumps["DMXGUSC"]);
        else throw std::runtime_error("no DMXGUS lump");
        std::vector<int16_t> progmap(256, -1);
        std::vector<uint32_t> inst_offs;
        size_t inst_bytes = 0;
        int missing = 0;
        for (int id = 0; id < 256; id++) {
            bool drum = id >= 128;
            if (!map.count(id)) continue;
            if (!all && (drum ? !drums.count(id - 128) : !progs.count(id))) continue;
            Instrument ip;
            if (!load_patch(patchdir + "/" + map[id] + ".pat", drum, drum ? id - 128 : 0, ip)) {
                fprintf(stderr, "mkaudio: patch %s.pat not found (instrument %d silent)\n", map[id].c_str(), id);
                missing++;
                continue;
            }
            std::vector<uint32_t> data_offs;
            for (auto &s : ip.samples) {
                if (s.modes & MODES_PINGPONG) unroll_pingpong(s);
                int maxamp = 0;
                for (auto x : s.data) maxamp = std::max(maxamp, std::abs((int)x));
                double vol = maxamp ? 32768.0 / maxamp : 1.0;   // Timidity ADJUST_SAMPLE_VOLUMES
                data_offs.push_back((uint32_t)b.pos());
                for (auto x : s.data) {
                    int v = (int)lrint(x * vol / 256.0);
                    b.u8((uint32_t)(std::max(-128, std::min(127, v)) & 0xff));
                }
                b.u8(0); b.u8(0);        // Timidity's two zeroed guard samples
                inst_bytes += s.data.size();
                b.align4();
            }
            progmap[id] = (int16_t)inst_offs.size();
            inst_offs.push_back((uint32_t)b.pos());
            b.u8((uint32_t)ip.samples.size()); b.u8(ip.drum); b.u8(ip.note); b.u8(0);
            for (size_t k = 0; k < ip.samples.size(); k++) {
                auto &s = ip.samples[k];
                b.u32(data_offs[k]); b.u32(s.data_length); b.u32(s.loop_start); b.u32(s.loop_end);
                b.u32(s.low_freq); b.u32(s.high_freq); b.u32(s.root_freq);
                b.u16(s.sample_rate); b.u8(s.panning); b.u8(s.modes);
                for (int e = 0; e < 12; e++) b.u8(s.env[e]);
                for (int e = 0; e < 3; e++) b.u8(s.trem[e]);
                for (int e = 0; e < 3; e++) b.u8(s.vib[e]);
                b.u16(0);
            }
        }
        b.align4();
        uint32_t inst_table = (uint32_t)b.pos();
        for (auto o : inst_offs) b.u32(o);
        uint32_t prog_map = (uint32_t)b.pos();
        for (auto v : progmap) b.u16((uint16_t)v);
        uint32_t sine = (uint32_t)b.pos();
        for (int i = 0; i < 1024; i++) b.u16((uint16_t)(int16_t)lrint(sin(2 * M_PI * i / 1024.0) * 32767));
        uint32_t vol = (uint32_t)b.pos();
        for (int i = 0; i < 128; i++) b.u32((uint32_t)lrint(pow(2.0, (i / 127.0 - 1) * 6) * 65536));
        uint32_t bfine = (uint32_t)b.pos();
        for (int i = 0; i < 256; i++) b.u32((uint32_t)lrint(pow(2.0, i / 3072.0) * 1073741824.0));
        uint32_t bcoarse = (uint32_t)b.pos();
        for (int i = 0; i < 128; i++) b.u32((uint32_t)lrint(pow(2.0, i / 12.0) * 65536));

        uint32_t hdr[16] = {'G' | 'B' << 8 | 'A' << 16 | (uint32_t)'S' << 24, GBAS_VERSION, (uint32_t)spf,
                            (uint32_t)lrint(rate), (uint32_t)sfx.size(), sfx_table, (uint32_t)mus.size(), mus_table,
                            (uint32_t)inst_offs.size(), inst_table, prog_map, sine, vol, bfine, bcoarse, 0};
        for (int i = 0; i < 16; i++) b.put32(4 * i, hdr[i]);
        FILE *f = fopen(args[0], "wb");
        if (!f) throw std::runtime_error(std::string("cannot write ") + args[0]);
        fwrite(b.d.data(), 1, b.d.size(), f);
        fclose(f);
        printf("GBA audio: %.0f Hz, %zu sfx (%zu bytes), %zu songs, %zu instruments (%zu bytes, %d missing), %zu bytes -> %s\n",
               rate, sfx.size(), sfx_bytes, mus.size(), inst_offs.size(), inst_bytes, missing, b.d.size(), args[0]);
    } catch (std::exception &e) {
        fprintf(stderr, "mkaudio: %s\n", e.what());
        return 1;
    }
    return 0;
}
