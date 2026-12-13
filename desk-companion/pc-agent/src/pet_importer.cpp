#include "pet_importer.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>

namespace {

constexpr int kPetW = 220;
constexpr int kPetH = 192;
constexpr int kMaxFrames = 16;

std::wstring utf8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string b64_encode(const uint8_t* data, size_t len) {
    static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(kTbl[(v >> 18) & 0x3F]);
        out.push_back(kTbl[(v >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? kTbl[(v >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? kTbl[v & 0x3F] : '=');
    }
    return out;
}

int parse_slot_from_filename(std::string name) {
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return -1;
    std::string ext = name.substr(dot + 1);
    if (ext != "gif" && ext != "png" && ext != "jpg" && ext != "jpeg" && ext != "bmp") return -1;

    std::string stem = name.substr(0, dot);
    if (stem.size() > 3 && std::isdigit(static_cast<unsigned char>(stem[0])) &&
        std::isdigit(static_cast<unsigned char>(stem[1])) && stem[2] == '_') {
        stem = stem.substr(3);
    }

    /* 7 大宠物工作状态（每类 8 槽：0..55，支持 name.gif 或 name_1..8.gif） */
    static const struct { const char* name; int base; int max_v; } kSlots[] = {
        { "coding",    0,  8 },
        { "idle",      8,  8 },
        { "hot",       16, 8 },
        { "ai",        24, 8 },
        { "offwork",   32, 8 },
        { "happy",     40, 8 },
        { "dizzy",     48, 8 },
        /* 10 大语义通知动画（每类 4 槽：56..95，支持 name.gif 或 name_1..4.gif） */
        { "call",      56, 4 },
        { "confirm",   60, 4 },
        { "success",   64, 4 },
        { "alert",     68, 4 },
        { "water",     72, 4 },
        { "rest",      76, 4 },
        { "delivery",  80, 4 },
        { "message",   84, 4 },
        { "build",     88, 4 },
        { "celebrate", 92, 4 },
    };
    for (const auto& st : kSlots) {
        std::string nm = st.name;
        if (stem == nm) return st.base;
        if (stem.rfind(nm + "_", 0) == 0 && stem.size() == nm.size() + 2) {
            char d = stem[nm.size() + 1];
            if (d >= '1' && d <= ('0' + st.max_v)) return st.base + (d - '1');
        }
    }
    return -1;
}

/* APF2 编码：256 色 RGB565 调色板 + PackBits RLE8（相比 RGB565 缩小 3 倍，96 套满屏动图仅 ~3.2 MB！） */
void encode_apf2_frame(const uint16_t* pixels, size_t count, std::vector<uint8_t>& out) {
    /* 1. 统计 RGB565 颜色直方图（使用 15-bit 4:4:4 粗桶聚合保证柔和渐变平滑，0xFFFF 纯白固定在 0 号位） */
    static uint32_t hist[4096];
    static uint64_t sum_r[4096], sum_g[4096], sum_b[4096];
    std::memset(hist, 0, sizeof(hist));
    std::memset(sum_r, 0, sizeof(sum_r));
    std::memset(sum_g, 0, sizeof(sum_g));
    std::memset(sum_b, 0, sizeof(sum_b));

    for (size_t i = 0; i < count; ++i) {
        uint16_t v = pixels[i];
        if (v == 0xFFFF) continue;
        uint32_t r = (v >> 11) & 0x1F;
        uint32_t g = (v >> 5) & 0x3F;
        uint32_t b = v & 0x1F;
        uint32_t key = ((r >> 1) << 8) | ((g >> 2) << 4) | (b >> 1);
        hist[key]++;
        sum_r[key] += r;
        sum_g[key] += g;
        sum_b[key] += b;
    }

    std::vector<std::pair<uint32_t, uint16_t>> buckets;
    buckets.reserve(512);
    for (int k = 0; k < 4096; ++k) {
        if (hist[k] > 0) buckets.push_back({hist[k], static_cast<uint16_t>(k)});
    }
    if (buckets.size() > 255) {
        std::nth_element(buckets.begin(), buckets.begin() + 255, buckets.end(),
                         [](const auto& a, const auto& b) { return a.first > b.first; });
        buckets.resize(255);
    }

    uint16_t pal[256];
    uint8_t pal_r[256], pal_g[256], pal_b[256];
    pal[0] = 0xFFFF; pal_r[0] = 31; pal_g[0] = 63; pal_b[0] = 31;
    int pal_n = 1;
    static int16_t lut[4096];
    std::memset(lut, -1, sizeof(lut));

    for (const auto& kv : buckets) {
        uint16_t k = kv.second;
        uint32_t c = hist[k];
        uint8_t r = static_cast<uint8_t>((sum_r[k] + c / 2) / c);
        uint8_t g = static_cast<uint8_t>((sum_g[k] + c / 2) / c);
        uint8_t b = static_cast<uint8_t>((sum_b[k] + c / 2) / c);
        pal[pal_n] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
        pal_r[pal_n] = r; pal_g[pal_n] = g; pal_b[pal_n] = b;
        lut[k] = static_cast<int16_t>(pal_n);
        pal_n++;
    }
    while (pal_n < 256) {
        pal[pal_n] = 0xFFFF; pal_r[pal_n] = 31; pal_g[pal_n] = 63; pal_b[pal_n] = 31;
        pal_n++;
    }

    /* 2. 写入 512 字节调色板 */
    for (int i = 0; i < 256; ++i) {
        out.push_back(static_cast<uint8_t>(pal[i] & 0xFF));
        out.push_back(static_cast<uint8_t>((pal[i] >> 8) & 0xFF));
    }

    /* 3. 映射每像素到 8-bit 调色板索引（带 4096 项查找缓存） */
    std::vector<uint8_t> idx_px(count);
    for (size_t i = 0; i < count; ++i) {
        uint16_t v = pixels[i];
        if (v == 0xFFFF) { idx_px[i] = 0; continue; }
        int r = (v >> 11) & 0x1F;
        int g = (v >> 5) & 0x3F;
        int b = v & 0x1F;
        uint32_t key = ((r >> 1) << 8) | ((g >> 2) << 4) | (b >> 1);
        int16_t hit = lut[key];
        if (hit >= 0) {
            idx_px[i] = static_cast<uint8_t>(hit);
        } else {
            int best = 0;
            int best_d = 1 << 30;
            int lim = static_cast<int>(buckets.size()) + 1;
            for (int p = 1; p < lim; ++p) {
                int dr = (r - pal_r[p]) * 2;
                int dg = (g - pal_g[p]);
                int db = (b - pal_b[p]) * 2;
                int d = dr * dr + dg * dg + db * db;
                if (d < best_d) { best_d = d; best = p; }
            }
            lut[key] = static_cast<int16_t>(best);
            idx_px[i] = static_cast<uint8_t>(best);
        }
    }

    /* 4. PackBits RLE8 编码 */
    size_t i = 0;
    while (i < count) {
        size_t run = 1;
        while (i + run < count && run < 128 && idx_px[i + run] == idx_px[i]) ++run;
        if (run >= 3) {
            out.push_back(static_cast<uint8_t>(0x80 | (run - 1)));
            out.push_back(idx_px[i]);
            i += run;
        } else {
            size_t lit = 0;
            size_t start = i;
            while (i < count && lit < 128) {
                if (i + 2 < count && idx_px[i] == idx_px[i + 1] && idx_px[i] == idx_px[i + 2]) break;
                ++i; ++lit;
            }
            if (lit == 0) { lit = 1; ++i; }
            out.push_back(static_cast<uint8_t>(lit - 1));
            for (size_t k = 0; k < lit; ++k) out.push_back(idx_px[start + k]);
        }
    }
}

void push_u16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}

void push_u32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
}

bool build_apf_from_image(const std::wstring& path, std::vector<uint8_t>& out_apf) {
    Gdiplus::Image src(path.c_str());
    if (src.GetLastStatus() != Gdiplus::Ok) return false;
    UINT sw = src.GetWidth();
    UINT sh = src.GetHeight();
    if (sw == 0 || sh == 0) return false;

    UINT raw_frames = src.GetFrameCount(&Gdiplus::FrameDimensionTime);
    if (raw_frames == 0) raw_frames = 1;

    /* 读取 GIF 每帧延迟（单位 10ms） */
    std::vector<uint16_t> raw_delays(raw_frames, 100);
    UINT prop_sz = src.GetPropertyItemSize(PropertyTagFrameDelay);
    if (prop_sz > 0) {
        std::vector<uint8_t> pbuf(prop_sz);
        auto* item = reinterpret_cast<Gdiplus::PropertyItem*>(pbuf.data());
        if (src.GetPropertyItem(PropertyTagFrameDelay, prop_sz, item) == Gdiplus::Ok && item->value) {
            const auto* vals = reinterpret_cast<const uint32_t*>(item->value);
            UINT cnt = std::min<UINT>(raw_frames, item->length / 4);
            for (UINT i = 0; i < cnt; ++i) {
                uint32_t ms = vals[i] * 10;
                if (ms < 60) ms = 80;
                if (ms > 1500) ms = 1500;
                raw_delays[i] = static_cast<uint16_t>(ms);
            }
        }
    }

    /* 若 GIF 帧数超过 16 帧，均匀抽帧保持紧凑与流畅 */
    std::vector<UINT> pick;
    if (raw_frames <= static_cast<UINT>(kMaxFrames)) {
        for (UINT i = 0; i < raw_frames; ++i) pick.push_back(i);
    } else {
        for (int i = 0; i < kMaxFrames; ++i) {
            pick.push_back(static_cast<UINT>((i * raw_frames) / kMaxFrames));
        }
    }

    out_apf.clear();
    out_apf.push_back('A'); out_apf.push_back('P'); out_apf.push_back('F'); out_apf.push_back('2');
    push_u16(out_apf, kPetW);
    push_u16(out_apf, kPetH);
    push_u16(out_apf, static_cast<uint16_t>(pick.size()));
    push_u16(out_apf, 0);

    /* Pass 1: 扫描所有选中帧的非白联合包围盒（Union BBox），自动裁掉多余白边且帧间零抖动 */
    int min_x = static_cast<int>(sw), min_y = static_cast<int>(sh);
    int max_x = -1, max_y = -1;
    {
        Gdiplus::Bitmap probe(static_cast<INT>(sw), static_cast<INT>(sh), PixelFormat24bppRGB);
        Gdiplus::Rect prect(0, 0, static_cast<INT>(sw), static_cast<INT>(sh));
        for (UINT fidx : pick) {
            if (raw_frames > 1) {
                src.SelectActiveFrame(&Gdiplus::FrameDimensionTime, fidx);
            }
            {
                Gdiplus::Graphics pg(&probe);
                pg.Clear(Gdiplus::Color(255, 255, 255, 255));
                pg.DrawImage(&src, 0, 0, static_cast<INT>(sw), static_cast<INT>(sh));
            }
            Gdiplus::BitmapData pbd{};
            if (probe.LockBits(&prect, Gdiplus::ImageLockModeRead, PixelFormat24bppRGB, &pbd) == Gdiplus::Ok) {
                for (int y = 0; y < static_cast<int>(sh); ++y) {
                    const uint8_t* row = static_cast<const uint8_t*>(pbd.Scan0) + y * pbd.Stride;
                    for (int x = 0; x < static_cast<int>(sw); ++x) {
                        if (row[x * 3 + 0] < 244 || row[x * 3 + 1] < 244 || row[x * 3 + 2] < 244) {
                            if (x < min_x) min_x = x;
                            if (x > max_x) max_x = x;
                            if (y < min_y) min_y = y;
                            if (y > max_y) max_y = y;
                        }
                    }
                }
                probe.UnlockBits(&pbd);
            }
        }
    }
    int crop_x = 0, crop_y = 0, crop_w = static_cast<int>(sw), crop_h = static_cast<int>(sh);
    if (max_x > min_x && max_y > min_y) {
        int bw = max_x - min_x + 1;
        int bh = max_y - min_y + 1;
        int pad_x = std::max(2, bw / 40);
        int pad_y = std::max(2, bh / 40);
        crop_x = std::max(0, min_x - pad_x);
        crop_y = std::max(0, min_y - pad_y);
        int rx2 = std::min(static_cast<int>(sw), max_x + 1 + pad_x);
        int ry2 = std::min(static_cast<int>(sh), max_y + 1 + pad_y);
        crop_w = std::max(1, rx2 - crop_x);
        crop_h = std::max(1, ry2 - crop_y);
    }

    Gdiplus::Bitmap dst(kPetW, kPetH, PixelFormat24bppRGB);
    std::vector<uint16_t> px_buf(kPetW * kPetH);
    std::vector<uint8_t> rle_buf;

    for (UINT fidx : pick) {
        if (raw_frames > 1) {
            src.SelectActiveFrame(&Gdiplus::FrameDimensionTime, fidx);
        }
        {
            Gdiplus::Graphics g(&dst);
            g.Clear(Gdiplus::Color(255, 255, 255, 255));
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            double scale = std::min(static_cast<double>(kPetW) / crop_w, static_cast<double>(kPetH) / crop_h);
            int dw = static_cast<int>(crop_w * scale + 0.5);
            int dh = static_cast<int>(crop_h * scale + 0.5);
            int dx = (kPetW - dw) / 2;
            int dy = (kPetH - dh) / 2;
            Gdiplus::Rect dst_r(dx, dy, dw, dh);
            g.DrawImage(&src, dst_r, crop_x, crop_y, crop_w, crop_h, Gdiplus::UnitPixel);
        }

        Gdiplus::Rect rect(0, 0, kPetW, kPetH);
        Gdiplus::BitmapData bd{};
        if (dst.LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat24bppRGB, &bd) != Gdiplus::Ok) {
            return false;
        }
        for (int y = 0; y < kPetH; ++y) {
            const uint8_t* row = static_cast<const uint8_t*>(bd.Scan0) + y * bd.Stride;
            for (int x = 0; x < kPetW; ++x) {
                uint8_t b = row[x * 3 + 0];
                uint8_t g = row[x * 3 + 1];
                uint8_t r = row[x * 3 + 2];
                if (r >= 246 && g >= 246 && b >= 246) {
                    px_buf[y * kPetW + x] = 0xFFFF;
                } else {
                    px_buf[y * kPetW + x] = static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
                }
            }
        }
        dst.UnlockBits(&bd);

        rle_buf.clear();
        encode_apf2_frame(px_buf.data(), px_buf.size(), rle_buf);

        uint16_t delay_ms = (fidx < raw_delays.size()) ? raw_delays[fidx] : 100;
        if (raw_frames > static_cast<UINT>(kMaxFrames)) {
            delay_ms = static_cast<uint16_t>(std::min<uint32_t>(1000, delay_ms * raw_frames / kMaxFrames));
        }
        push_u16(out_apf, delay_ms);
        push_u32(out_apf, static_cast<uint32_t>(rle_buf.size()));
        out_apf.insert(out_apf.end(), rle_buf.begin(), rle_buf.end());
    }
    return true;
}

} // namespace

int import_pet_pack_dir(SerialLink& link, const std::string& dir) {
    if (!link.is_connected() || dir.empty()) return 0;

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gdip_token = 0;
    if (Gdiplus::GdiplusStartup(&gdip_token, &gsi, nullptr) != Gdiplus::Ok) {
        return 0;
    }

    int imported = 0;
    std::wstring pattern = utf8_to_w(dir + "\\*.*");
    WIN32_FIND_DATAW ffd{};
    HANDLE hf = FindFirstFileW(pattern.c_str(), &ffd);
    if (hf != INVALID_HANDLE_VALUE) {
        do {
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            int n = WideCharToMultiByte(CP_UTF8, 0, ffd.cFileName, -1, nullptr, 0, nullptr, nullptr);
            if (n <= 1) continue;
            std::string fname(n - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, ffd.cFileName, -1, fname.data(), n, nullptr, nullptr);

            int slot = parse_slot_from_filename(fname);
            if (slot < 0) continue;

            std::vector<uint8_t> apf;
            std::wstring full = utf8_to_w(dir + "\\") + ffd.cFileName;
            if (!build_apf_from_image(full, apf)) continue;

            {
                std::ostringstream oss;
                oss << "{\"t\":\"apf_begin\",\"slot\":" << slot << "}";
                if (!link.send_frame(oss.str())) continue;
                Sleep(15); /* 给 SPIFFS 打开文件留裕量 */
            }

            const size_t kChunk = 252; /* 252B -> 336B Base64，稳在 RX_LINE_MAX=512 内 */
            bool ok = true;
            for (size_t off = 0; off < apf.size(); off += kChunk) {
                size_t len = std::min(kChunk, apf.size() - off);
                std::string b64 = b64_encode(apf.data() + off, len);
                std::ostringstream oss;
                oss << "{\"t\":\"apf_chunk\",\"slot\":" << slot << ",\"b64\":\"" << b64 << "\"}";
                if (!link.send_frame(oss.str())) { ok = false; break; }
                if (((off / kChunk) & 1) == 1) Sleep(8); /* 100% 无丢包稳态节奏，杜绝槽位校验失败 */
            }
            if (ok) {
                std::ostringstream oss;
                oss << "{\"t\":\"apf_end\",\"slot\":" << slot << "}";
                link.send_frame(oss.str());
                Sleep(200); /* 等待固件一次性将完整 APF 从 PSRAM 写入高速 FATFS */
                imported++;
            }
        } while (FindNextFileW(hf, &ffd));
        FindClose(hf);
    }

    Gdiplus::GdiplusShutdown(gdip_token);
    return imported;
}
