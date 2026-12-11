#include "design.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace tofu {

const char* kindName(Kind k) {
    switch (k) {
        case Kind::Soft: return "soft";
        case Kind::Hard: return "hard";
        case Kind::Fixed: return "fixed";
    }
    return "?";
}

bool parseKind(const std::string& s, Kind& k) {
    if (s == "soft") k = Kind::Soft;
    else if (s == "hard") k = Kind::Hard;
    else if (s == "fixed") k = Kind::Fixed;
    else return false;
    return true;
}

namespace {

std::ifstream openOrThrow(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open " + path);
    return in;
}

// Splits a line into whitespace-separated tokens; drops '\r' and '#' comments.
std::vector<std::string> tokens(std::string line) {
    line.erase(std::remove(line.begin(), line.end(), '\r'), line.end());
    if (auto p = line.find('#'); p != std::string::npos) line.resize(p);
    std::istringstream ss(line);
    std::vector<std::string> t;
    for (std::string s; ss >> s;) t.push_back(s);
    return t;
}

double toDouble(const std::string& s, const std::string& where) {
    try {
        size_t used = 0;
        double v = std::stod(s, &used);
        if (used != s.size()) throw std::invalid_argument(s);
        return v;
    } catch (const std::exception&) {
        throw std::runtime_error(where + ": bad number '" + s + "'");
    }
}

void readBlocks(const std::string& path, bool allSoft, Design& d) {
    auto in = openOrThrow(path);
    std::string line;
    int lineNo = 0;
    std::vector<std::string> padOrder;
    while (std::getline(in, line)) {
        ++lineNo;
        std::string where = path + ":" + std::to_string(lineNo);
        auto t = tokens(line);
        if (t.size() < 2) continue;
        Module m;
        m.name = t[0];
        if (t[1] == "softrectangular") {
            if (t.size() < 5) throw std::runtime_error(where + ": short soft block line");
            m.kind = Kind::Soft;
            m.area = toDouble(t[2], where);
            m.arMin = toDouble(t[3], where);
            m.arMax = toDouble(t[4], where);
        } else if (t[1] == "hardrectilinear") {
            // name hardrectilinear 4 (x0, y0) (x1, y1) (x2, y2) (x3, y3)
            std::string rest;
            for (size_t i = 3; i < t.size(); ++i) rest += t[i] + " ";
            std::replace_if(rest.begin(), rest.end(),
                            [](char c) { return c == '(' || c == ')' || c == ','; }, ' ');
            std::istringstream ss(rest);
            std::vector<double> v;
            for (std::string s; ss >> s;) v.push_back(toDouble(s, where));
            if (t[2] != "4" || v.size() != 8)
                throw std::runtime_error(where + ": only rectangular hard blocks are supported");
            double xmin = std::min({v[0], v[2], v[4], v[6]}), xmax = std::max({v[0], v[2], v[4], v[6]});
            double ymin = std::min({v[1], v[3], v[5], v[7]}), ymax = std::max({v[1], v[3], v[5], v[7]});
            double w = xmax - xmin, h = ymax - ymin;
            m.area = w * h;
            if (allSoft) {
                m.kind = Kind::Soft;
            } else {
                m.kind = Kind::Hard;
                m.w0 = w;
                m.h0 = h;
            }
        } else if (t[1] == "terminal") {
            if (d.padIndex.count(m.name)) throw std::runtime_error(where + ": duplicate pad " + m.name);
            d.padIndex[m.name] = static_cast<int>(d.pads.size());
            d.pads.push_back({m.name, 0, 0});
            continue;
        } else {
            continue;  // header lines such as "NumTerminals : 69"
        }
        if (m.area <= 0) throw std::runtime_error(where + ": non-positive area");
        if (d.modIndex.count(m.name)) throw std::runtime_error(where + ": duplicate module " + m.name);
        d.modIndex[m.name] = d.numModules();
        d.modules.push_back(m);
        d.totalArea += m.area;
    }
    if (d.modules.empty()) throw std::runtime_error(path + ": no modules");
}

void readPl(const std::string& path, Design& d) {
    auto in = openOrThrow(path);
    std::string line;
    std::vector<bool> seen(d.pads.size(), false);
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        auto t = tokens(line);
        if (t.size() < 3) continue;
        auto it = d.padIndex.find(t[0]);
        if (it == d.padIndex.end()) continue;  // module positions are not used
        std::string where = path + ":" + std::to_string(lineNo);
        Pad& p = d.pads[it->second];
        p.x = toDouble(t[1], where);
        p.y = toDouble(t[2], where);
        seen[it->second] = true;
    }
    for (size_t i = 0; i < seen.size(); ++i)
        if (!seen[i]) throw std::runtime_error(path + ": no coordinates for pad " + d.pads[i].name);
    for (const Pad& p : d.pads) {
        d.padMaxX = std::max(d.padMaxX, p.x);
        d.padMaxY = std::max(d.padMaxY, p.y);
    }
}

void readNets(const std::string& path, Design& d) {
    auto in = openOrThrow(path);
    std::string line;
    int left = 0, lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        std::string where = path + ":" + std::to_string(lineNo);
        auto t = tokens(line);
        if (t.empty()) continue;
        if (t[0].rfind("NetDegree", 0) == 0) {
            if (left > 0) throw std::runtime_error(where + ": previous net is incomplete");
            // "NetDegree : k", "NetDegree :k" or "NetDegree : k <net name>" (ibm10)
            std::string num = t.size() >= 3 && t[1] == ":" ? t[2] : t.size() >= 2 ? t[1] : "";
            if (!num.empty() && num[0] == ':') num.erase(0, 1);
            left = static_cast<int>(toDouble(num, where));
            d.nets.emplace_back();
            continue;
        }
        if (left == 0) continue;  // header lines
        // "<name> B" optionally followed by a pin offset ": %x %y", which is ignored
        Net& n = d.nets.back();
        if (auto m = d.modIndex.find(t[0]); m != d.modIndex.end()) {
            if (std::find(n.mods.begin(), n.mods.end(), m->second) == n.mods.end()) n.mods.push_back(m->second);
        } else if (auto p = d.padIndex.find(t[0]); p != d.padIndex.end()) {
            if (std::find(n.pads.begin(), n.pads.end(), p->second) == n.pads.end()) n.pads.push_back(p->second);
        } else {
            throw std::runtime_error(where + ": unknown pin " + t[0]);
        }
        --left;
    }
    if (left > 0) throw std::runtime_error(path + ": last net is incomplete");
}

}  // namespace

Design readBookshelf(const std::string& prefix, bool allSoft) {
    Design d;
    auto slash = prefix.find_last_of('/');
    d.name = slash == std::string::npos ? prefix : prefix.substr(slash + 1);
    readBlocks(prefix + ".blocks", allSoft, d);
    readPl(prefix + ".pl", d);
    readNets(prefix + ".nets", d);
    return d;
}

bool defaultAllSoft(const std::string& prefix) {
    return prefix.find("gsrc/") != std::string::npos || prefix.find("mcnc/") != std::string::npos;
}

}  // namespace tofu
