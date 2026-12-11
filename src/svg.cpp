#include "svg.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace tofu {

namespace {
const char* fillOf(Kind k) {
    switch (k) {
        case Kind::Soft: return "#e8a29a";
        case Kind::Hard: return "#8fb3d9";
        case Kind::Fixed: return "#b0b0b0";
    }
    return "#ffffff";
}

std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '<') r += "&lt;";
        else if (c == '>') r += "&gt;";
        else if (c == '&') r += "&amp;";
        else if (c == '"') r += "&quot;";
        else r += c;
    }
    return r;
}
}  // namespace

void writeSvg(const std::string& path, const Design& d, const Floorplan& fp, const SvgOptions& opt) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write " + path);
    // drawing area covers both the fixed outline and the actual bounding box
    double W = std::max(fp.W, fp.actualW()), H = std::max(fp.H, fp.actualH());
    double s = opt.sizePx / std::max(W, H);
    const double margin = 10, titleH = opt.title.empty() ? 0 : 24;
    double pw = W * s + 2 * margin, ph = H * s + 2 * margin + titleH;
    auto X = [&](double x) { return margin + x * s; };
    auto Y = [&](double y) { return margin + titleH + (H - y) * s; };  // flip: y grows upwards

    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << fmt(pw) << "\" height=\"" << fmt(ph)
        << "\" viewBox=\"0 0 " << fmt(pw) << " " << fmt(ph) << "\">\n";
    out << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";
    if (!opt.title.empty())
        out << "<text x=\"" << margin << "\" y=\"18\" font-family=\"sans-serif\" font-size=\"14\">"
            << esc(opt.title) << "</text>\n";
    // fixed outline (dashed) and actual bounding box (dotted)
    out << "<rect x=\"" << fmt(X(0)) << "\" y=\"" << fmt(Y(fp.H)) << "\" width=\"" << fmt(fp.W * s)
        << "\" height=\"" << fmt(fp.H * s) << "\" fill=\"none\" stroke=\"black\" stroke-dasharray=\"6 3\"/>\n";
    double aw = fp.actualW(), ah = fp.actualH();
    out << "<rect x=\"" << fmt(X(0)) << "\" y=\"" << fmt(Y(ah)) << "\" width=\"" << fmt(aw * s)
        << "\" height=\"" << fmt(ah * s) << "\" fill=\"none\" stroke=\"#555\" stroke-dasharray=\"2 2\"/>\n";

    double sw = std::max(0.2, std::min(1.0, 200.0 / std::max<size_t>(1, d.modules.size())));
    for (size_t i = 0; i < d.modules.size(); ++i) {
        const Placement& p = fp.place[i];
        out << "<g><title>" << esc(d.modules[i].name) << " (" << kindName(p.kind) << ")</title>";
        for (const Rect& r : p.rects)
            out << "<rect x=\"" << fmt(X(r.x)) << "\" y=\"" << fmt(Y(r.y1())) << "\" width=\"" << fmt(r.w * s)
                << "\" height=\"" << fmt(r.h * s) << "\" fill=\"" << fillOf(p.kind)
                << "\" stroke=\"#333\" stroke-width=\"" << fmt(sw) << "\"/>";
        out << "</g>\n";
        if (opt.labels) {
            Rect b = p.bbox();
            out << "<text x=\"" << fmt(X(b.cx())) << "\" y=\"" << fmt(Y(b.cy()))
                << "\" font-family=\"sans-serif\" font-size=\"9\" text-anchor=\"middle\" "
                   "dominant-baseline=\"middle\">"
                << esc(d.modules[i].name) << "</text>\n";
        }
    }
    out << "</svg>\n";
}

}  // namespace tofu
