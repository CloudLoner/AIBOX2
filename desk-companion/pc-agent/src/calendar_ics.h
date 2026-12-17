#pragma once
/* ICS 日历解析与重复事件展开。纯逻辑、不依赖 Win32，时间一律用「本地墙上时间秒数」
 * （把本地时间当成 UTC 计算的秒数），避免时区/夏令时分支；UTC 时间用调用方给出的偏移换算到本地。 */
#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

namespace ics {

struct Event {
    std::string uid, summary, rrule;
    long long start = 0;     /* 本地墙上时间秒 */
    long long recur_id = 0;  /* 非 0：覆盖某个重复实例 */
    bool all_day = false;
    bool cancelled = false;
    std::vector<long long> exdates;
};

struct Occurrence {
    long long t = 0;
    std::string uid, summary;
};

inline long long days_from_civil(long long y, unsigned m, unsigned d) {
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<long long>(doe) - 719468;
}

inline void civil_from_days(long long z, long long& y, unsigned& m, unsigned& d) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<long long>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}

inline long long floor_div(long long a, long long b) {
    long long q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

inline int weekday_of_day(long long day) { /* 0 = 周日 */
    return static_cast<int>(((day + 4) % 7 + 7) % 7);
}

/* 解析 "20260101T093000[Z]" 或 "20260101"。成功返回 true。 */
inline bool parse_time(const std::string& v, bool tz_utc, long long utc_offset, long long& out, bool& date_only) {
    if (v.size() < 8) return false;
    for (int i = 0; i < 8; ++i) if (v[i] < '0' || v[i] > '9') return false;
    long long y = std::atoll(v.substr(0, 4).c_str());
    unsigned mo = static_cast<unsigned>(std::atoi(v.substr(4, 2).c_str()));
    unsigned d = static_cast<unsigned>(std::atoi(v.substr(6, 2).c_str()));
    long long secs = 0;
    date_only = true;
    if (v.size() >= 15 && v[8] == 'T') {
        date_only = false;
        secs = std::atoi(v.substr(9, 2).c_str()) * 3600 + std::atoi(v.substr(11, 2).c_str()) * 60 +
               std::atoi(v.substr(13, 2).c_str());
    }
    out = days_from_civil(y, mo, d) * 86400 + secs;
    if (!date_only && (tz_utc || v.back() == 'Z')) out += utc_offset;
    return true;
}

inline std::string upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 32);
    return s;
}

inline std::string unescape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            o.push_back((n == 'n' || n == 'N') ? ' ' : n);
        } else {
            o.push_back(s[i]);
        }
    }
    return o;
}

inline std::vector<Event> parse(const std::string& text, long long utc_offset) {
    std::vector<std::string> lines;
    {
        std::string cur;
        size_t i = 0;
        while (i <= text.size()) {
            size_t e = text.find('\n', i);
            if (e == std::string::npos) e = text.size();
            std::string ln = text.substr(i, e - i);
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();
            if (!ln.empty() && (ln[0] == ' ' || ln[0] == '\t')) {
                cur += ln.substr(1);
            } else {
                if (!cur.empty()) lines.push_back(cur);
                cur = ln;
            }
            i = e + 1;
        }
        if (!cur.empty()) lines.push_back(cur);
    }

    std::vector<Event> out;
    Event ev;
    bool in_ev = false;
    for (const std::string& ln : lines) {
        if (ln == "BEGIN:VEVENT") { ev = Event(); in_ev = true; continue; }
        if (ln == "END:VEVENT") {
            if (in_ev && ev.start != 0 && !ev.all_day) out.push_back(ev);
            in_ev = false;
            continue;
        }
        if (!in_ev) continue;
        size_t colon = ln.find(':');
        if (colon == std::string::npos) continue;
        std::string head = ln.substr(0, colon);
        std::string val = ln.substr(colon + 1);
        size_t semi = head.find(';');
        std::string name = upper(head.substr(0, semi));
        std::string params = semi == std::string::npos ? "" : upper(head.substr(semi + 1));
        bool tz_utc = params.find("TZID=UTC") != std::string::npos;
        bool date_only = false;
        if (name == "UID") ev.uid = val;
        else if (name == "SUMMARY") ev.summary = unescape(val);
        else if (name == "STATUS") ev.cancelled = upper(val) == "CANCELLED";
        else if (name == "RRULE") ev.rrule = val;
        else if (name == "DTSTART") {
            long long t = 0;
            if (parse_time(val, tz_utc, utc_offset, t, date_only)) { ev.start = t; ev.all_day = date_only; }
        } else if (name == "RECURRENCE-ID") {
            long long t = 0;
            if (parse_time(val, tz_utc, utc_offset, t, date_only)) ev.recur_id = t;
        } else if (name == "EXDATE") {
            size_t p = 0;
            while (p <= val.size()) {
                size_t c = val.find(',', p);
                if (c == std::string::npos) c = val.size();
                long long t = 0;
                if (parse_time(val.substr(p, c - p), tz_utc, utc_offset, t, date_only)) ev.exdates.push_back(t);
                p = c + 1;
            }
        }
    }
    return out;
}

struct Rule {
    std::string freq;
    int interval = 1;
    int count = 0;
    long long until = 0;  /* 0 = 无 */
    bool byday[7] = {false, false, false, false, false, false, false};
    bool has_byday = false;
};

inline Rule parse_rule(const std::string& r, long long utc_offset) {
    Rule rule;
    size_t p = 0;
    while (p <= r.size()) {
        size_t sc = r.find(';', p);
        if (sc == std::string::npos) sc = r.size();
        std::string kv = r.substr(p, sc - p);
        p = sc + 1;
        size_t eq = kv.find('=');
        if (eq == std::string::npos) continue;
        std::string k = upper(kv.substr(0, eq)), v = kv.substr(eq + 1);
        if (k == "FREQ") rule.freq = upper(v);
        else if (k == "INTERVAL") rule.interval = std::max(1, std::atoi(v.c_str()));
        else if (k == "COUNT") rule.count = std::atoi(v.c_str());
        else if (k == "UNTIL") {
            long long t = 0; bool dno = false;
            if (parse_time(v, false, utc_offset, t, dno)) rule.until = dno ? t + 86399 : t;
        } else if (k == "BYDAY") {
            static const char* names[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
            for (int i = 0; i < 7; ++i) {
                if (upper(v).find(names[i]) != std::string::npos) { rule.byday[i] = true; rule.has_byday = true; }
            }
        }
    }
    return rule;
}

/* 展开 [from, to]（本地墙上时间秒）内的所有实例，按时间排序 */
inline std::vector<Occurrence> expand(const std::vector<Event>& events, long long from, long long to,
                                      long long utc_offset) {
    std::vector<Occurrence> out;
    auto overridden = [&](const Event& m, long long t) {
        for (const Event& o : events) {
            if (o.recur_id == t && o.uid == m.uid && o.recur_id != 0) return true;
        }
        return false;
    };

    for (const Event& e : events) {
        if (e.recur_id != 0 || e.rrule.empty()) {
            if (!e.cancelled && e.start >= from && e.start <= to) out.push_back({e.start, e.uid, e.summary});
            continue;
        }
        if (e.cancelled) continue;
        Rule r = parse_rule(e.rrule, utc_offset);
        const long long start_day = floor_div(e.start, 86400);
        const long long tod = e.start - start_day * 86400;
        const long long from_day = floor_div(from, 86400);
        const long long to_day = floor_div(to, 86400);
        const long long first = r.count > 0 ? start_day : std::max(start_day, from_day - 1);
        long long y0; unsigned m0, d0;
        civil_from_days(start_day, y0, m0, d0);
        const long long week0 = start_day - ((weekday_of_day(start_day) + 6) % 7);
        int emitted = 0;

        for (long long d = first; d <= to_day && d - first < 40000; ++d) {
            if (d < start_day) continue;
            bool hit = false;
            if (r.freq == "DAILY") {
                hit = (d - start_day) % r.interval == 0;
            } else if (r.freq == "WEEKLY") {
                long long wk = floor_div(d - week0, 7);
                int wd = weekday_of_day(d);
                bool day_ok = r.has_byday ? r.byday[wd] : (wd == weekday_of_day(start_day));
                hit = day_ok && wk % r.interval == 0;
            } else if (r.freq == "MONTHLY") {
                long long y; unsigned m, dd;
                civil_from_days(d, y, m, dd);
                long long months = (y - y0) * 12 + static_cast<long long>(m) - static_cast<long long>(m0);
                hit = dd == d0 && months % r.interval == 0;
            } else if (r.freq == "YEARLY") {
                long long y; unsigned m, dd;
                civil_from_days(d, y, m, dd);
                hit = m == m0 && dd == d0 && (y - y0) % r.interval == 0;
            }
            if (!hit) continue;
            long long t = d * 86400 + tod;
            if (r.until != 0 && t > r.until) break;
            ++emitted;
            if (r.count > 0 && emitted > r.count) break;
            if (t < from || t > to) continue;
            if (std::find(e.exdates.begin(), e.exdates.end(), t) != e.exdates.end()) continue;
            if (overridden(e, t)) continue;
            out.push_back({t, e.uid, e.summary});
        }
    }
    std::sort(out.begin(), out.end(), [](const Occurrence& a, const Occurrence& b) { return a.t < b.t; });
    return out;
}

} // namespace ics
