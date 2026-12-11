#include "floorplan.hpp"

#include <charconv>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace tofu {

Rect Placement::bbox() const {
    Rect b = rects.front();
    for (size_t i = 1; i < rects.size(); ++i) b = unite(b, rects[i]);
    return b;
}

double Placement::area() const {
    double a = 0;
    for (const Rect& r : rects) a += r.area();
    return a;
}

double Floorplan::actualW() const {
    double w = 0;
    for (const Placement& p : place)
        for (const Rect& r : p.rects) w = std::max(w, r.x1());
    return w;
}

double Floorplan::actualH() const {
    double h = 0;
    for (const Placement& p : place)
        for (const Rect& r : p.rects) h = std::max(h, r.y1());
    return h;
}

std::string fmt(double v) {
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), v);
    return std::string(buf, res.ptr);
}

Floorplan readFp(const std::string& path, const Design& d) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open " + path);
    Floorplan fp;
    fp.place.resize(d.modules.size());
    std::vector<bool> seen(d.modules.size(), false);
    bool haveOutline = false;
    std::string line;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        std::string where = path + ":" + std::to_string(lineNo);
        if (auto p = line.find('#'); p != std::string::npos) line.resize(p);
        std::istringstream ss(line);
        std::vector<std::string> t;
        for (std::string s; ss >> s;) t.push_back(s);
        if (t.empty()) continue;
        auto num = [&](const std::string& s) {
            try {
                size_t used = 0;
                double v = std::stod(s, &used);
                if (used == s.size()) return v;
            } catch (const std::exception&) {
            }
            throw std::runtime_error(where + ": bad number '" + s + "'");
        };
        if (t[0] == "Design") {
            if (t.size() > 1) fp.design = t[1];
        } else if (t[0] == "Outline") {
            if (t.size() != 3) throw std::runtime_error(where + ": Outline needs W H");
            fp.W = num(t[1]);
            fp.H = num(t[2]);
            haveOutline = true;
        } else if (t[0] == "NumModules") {
            continue;
        } else {
            auto it = d.modIndex.find(t[0]);
            if (it == d.modIndex.end()) throw std::runtime_error(where + ": unknown module " + t[0]);
            if (seen[it->second]) throw std::runtime_error(where + ": module " + t[0] + " listed twice");
            if (t.size() < 6 || (t.size() - 2) % 4 != 0)
                throw std::runtime_error(where + ": expected <name> <kind> (x y w h)+");
            Placement& p = fp.place[it->second];
            if (!parseKind(t[1], p.kind)) throw std::runtime_error(where + ": bad kind " + t[1]);
            for (size_t i = 2; i < t.size(); i += 4)
                p.rects.push_back({num(t[i]), num(t[i + 1]), num(t[i + 2]), num(t[i + 3])});
            seen[it->second] = true;
        }
    }
    if (!haveOutline) throw std::runtime_error(path + ": no Outline line");
    for (size_t i = 0; i < seen.size(); ++i)
        if (!seen[i]) throw std::runtime_error(path + ": module " + d.modules[i].name + " missing");
    return fp;
}

void writeFp(const std::string& path, const Design& d, const Floorplan& fp, const std::string& comment) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    if (!comment.empty()) out << "# " << comment << "\n";
    out << "Design " << d.name << "\n";
    out << "Outline " << fmt(fp.W) << " " << fmt(fp.H) << "\n";
    out << "NumModules " << d.modules.size() << "\n";
    for (size_t i = 0; i < d.modules.size(); ++i) {
        const Placement& p = fp.place[i];
        out << d.modules[i].name << " " << kindName(p.kind);
        for (const Rect& r : p.rects) out << " " << fmt(r.x) << " " << fmt(r.y) << " " << fmt(r.w) << " " << fmt(r.h);
        out << "\n";
    }
    if (!out) throw std::runtime_error("error writing " + path);
}

}  // namespace tofu
