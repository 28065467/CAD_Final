// tofu: floorplan refinement for whitespace reduction (reproduction of TOFU, DATE'23).
//
// Modes: eval (check and measure), legalize (constraint-graph legalization),
// relocate (legalization followed by module relocation, Algorithm 1), full (legalization,
// Algorithm 1, then area reallocation, Algorithm 2).

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

#include "design.hpp"
#include "evaluate.hpp"
#include "floorplan.hpp"
#include "legalize.hpp"
#include "reallocate.hpp"
#include "relocate.hpp"
#include "socp.hpp"
#include "svg.hpp"

using namespace tofu;

namespace {

const char* kUsage =
    "usage: tofu -d <design_prefix> -i <in.fp> [options]\n"
    "  -d <prefix>       Bookshelf design, reads <prefix>.blocks/.nets/.pl\n"
    "  -i <in.fp>        input floorplan\n"
    "  -o <out.fp>       write the resulting floorplan\n"
    "  --mode <m>        eval (default) | legalize | relocate (legalize + Algorithm 1)\n"
    "                    | full (legalize + Algorithm 1 + Algorithm 2)\n"
    "  --no-relocate     full mode without Algorithm 1 (ablation)\n"
    "  --hpwl-tol <r>    Algorithm 2: relative HPWL increase allowed per step (default 0.001)\n"
    "  --cell-frac <f>   grid cell = f * sqrt(median module area) (default 0.1)\n"
    "  --max-cells <k>   grid cells per axis at most (default 2048)\n"
    "  --max-passes <k>  relocation passes at most (default 50)\n"
    "  --lr-iter <k>     lr: Lagrangian iterations per weight (default 200)\n"
    "  --lr-rounds <k>   lr: weights tried (default 12)\n"
    "  --realloc-solver <s>  shape solver inside Algorithm 2 (default: greedy if\n"
    "                    --solver is lr, else as --solver)\n"
    "  --no-adaptive     paper behaviour: stop at the first discarded relocation pass\n"
    "  --no-repair       no repair pass for modules overlapping pre-placed ones\n"
    "  --rule <r>        constraint-graph rule: tofu (default) | ufo (baseline [5])\n"
    "  --max-iter <k>    reshaping iterations of the legalizer (default 3000)\n"
    "  --no-reshape      legalize without reshaping soft modules\n"
    "  --solver <s>      shapes in legalization: lr (default: our Lagrangian relaxation, then\n"
    "                    greedy) | greedy (our heuristic alone) | gurobi\n"
    "                    (SOCP of Eq. (2) as in the paper; needs bin/tofu-gurobi)\n"
    "  --svg <out.svg>   draw the resulting floorplan\n"
    "  --labels          module names in the drawing\n"
    "  --all-soft        treat hard blocks as soft (default for gsrc/ and mcnc/ designs)\n"
    "  --no-all-soft     keep hard blocks hard\n"
    "  --tol <abs>       coordinate tolerance of the input check (default 1e-6;\n"
    "                    use 5e-6 * outline for Corblivar output, see README)\n"
    "  --json            print the result as one JSON line\n";

struct Options {
    std::string design, input, output, svg, mode = "eval";
    bool labels = false, json = false;
    int allSoft = -1;  // -1: decide from the path
    double tol = kDefaultTol;
    LegalizeOptions leg;
    RelocateOptions rel;
    ReallocateOptions real;
    bool relocateStep = true;
};

Options parseArgs(int argc, char** argv) {
    Options o;
    bool reallocSolverSet = false;
    ShapeSolver reallocSolver = ShapeSolver::Greedy;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error("missing value for " + a);
            return argv[++i];
        };
        if (a == "-d") o.design = value();
        else if (a == "-i") o.input = value();
        else if (a == "-o") o.output = value();
        else if (a == "--mode") o.mode = value();
        else if (a == "--svg") o.svg = value();
        else if (a == "--labels") o.labels = true;
        else if (a == "--all-soft") o.allSoft = 1;
        else if (a == "--no-all-soft") o.allSoft = 0;
        else if (a == "--tol") o.tol = std::stod(value());
        else if (a == "--json") o.json = true;
        else if (a == "--rule") {
            if (!parseCgRule(value(), o.leg.rule)) throw std::runtime_error("bad --rule");
        }
        else if (a == "--max-iter") o.leg.maxIter = std::stoi(value());
        else if (a == "--no-reshape") o.leg.reshape = false;
        else if (a == "--solver") {
            if (!parseShapeSolver(value(), o.leg.solver)) throw std::runtime_error("bad --solver");
            if (o.leg.solver == ShapeSolver::Gurobi && !gurobiAvailable())
                throw std::runtime_error("this binary is built without Gurobi (make GUROBI=1 -> bin/tofu-gurobi)");
        }
        else if (a == "--max-passes") o.rel.maxPasses = std::stoi(value());
        else if (a == "--lr-iter") o.leg.lrIter = std::stoi(value());
        else if (a == "--lr-rounds") o.leg.lrRounds = std::stoi(value());
        else if (a == "--realloc-solver") {
            reallocSolverSet = true;
            if (!parseShapeSolver(value(), reallocSolver)) throw std::runtime_error("bad --realloc-solver");
        }
        else if (a == "--no-adaptive") o.rel.adaptive = false;
        else if (a == "--no-repair") o.rel.repair = false;
        else if (a == "--no-relocate") o.relocateStep = false;
        else if (a == "--hpwl-tol") o.real.hpwlTol = std::stod(value());
        else if (a == "--cell-frac") o.rel.cellFrac = o.real.cellFrac = std::stod(value());
        else if (a == "--max-cells") o.rel.maxCells = o.real.maxCells = std::stoi(value());
        else if (a == "-h" || a == "--help") { std::cout << kUsage; std::exit(0); }
        else throw std::runtime_error("unknown option " + a);
    }
    if (o.design.empty() || o.input.empty()) throw std::runtime_error("-d and -i are required");
    o.rel.leg = o.leg;
    o.real.leg = o.leg;
    // Algorithm 2 legalizes hundreds of times; there the heuristic alone gives about the same
    // result as lr (whose result it then refines) at a fraction of the time
    if (reallocSolverSet) o.real.leg.solver = reallocSolver;
    else if (o.leg.solver == ShapeSolver::Lagrange) o.real.leg.solver = ShapeSolver::Greedy;
    if (o.mode != "eval" && o.mode != "legalize" && o.mode != "relocate" && o.mode != "full") throw std::runtime_error("unknown mode " + o.mode);
    return o;
}

double seconds(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    try {
        opt = parseArgs(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n" << kUsage;
        return 2;
    }
    try {
        auto t0 = std::chrono::steady_clock::now();
        bool allSoft = opt.allSoft < 0 ? defaultAllSoft(opt.design) : opt.allSoft == 1;
        Design d = readBookshelf(opt.design, allSoft);
        Floorplan fp = readFp(opt.input, d);
        double readTime = seconds(t0);

        // the input is checked with --tol; results of tofu itself are checked strictly
        Legality inL = checkLegality(d, fp, opt.tol);
        Metrics inM = evaluate(d, fp);
        double checkTol = opt.tol;
        auto t1 = std::chrono::steady_clock::now();
        LegalizeStats ls;
        RelocateStats rs;
        Metrics legM;
        bool legLegal = false;
        double legTime = 0;
        if (opt.mode != "eval") {
            fp = legalize(d, fp, opt.leg, &ls);
            checkTol = kDefaultTol;
            legM = evaluate(d, fp);
            legLegal = checkLegality(d, fp, checkTol, 0).legal();
            legTime = seconds(t1);
        }
        Metrics relM = legM;
        ReallocateStats as;
        if (opt.mode == "relocate" || (opt.mode == "full" && opt.relocateStep)) {
            fp = relocate(d, fp, opt.rel, &rs);
            relM = evaluate(d, fp);
        }
        if (opt.mode == "full") fp = reallocate(d, fp, opt.real, &as);
        double runTime = seconds(t1);
        int moves = 0;
        for (const RelocatePass& p : rs.passes) moves += p.moves;

        Legality L = checkLegality(d, fp, checkTol);
        Metrics m = evaluate(d, fp);
        if (!opt.output.empty()) writeFp(opt.output, d, fp, "written by tofu, mode " + opt.mode);
        if (!opt.svg.empty()) {
            char title[256];
            std::snprintf(title, sizeof(title), "%s  HPWL=%.0f  WS=%.2f%%%s", d.name.c_str(), m.hpwl, m.wsPct,
                          L.legal() ? "" : "  ILLEGAL");
            writeSvg(opt.svg, d, fp, {800, opt.labels, title});
        }

        if (opt.json) {
            std::printf("{\"design\":\"%s\",\"mode\":\"%s\",\"modules\":%d,\"nets\":%zu,\"legal\":%s,"
                        "\"violations\":%zu,\"hpwl\":%.17g,\"ws_pct\":%.17g,\"ws_outline_pct\":%.17g,"
                        "\"actual_w\":%.17g,\"actual_h\":%.17g,\"outline_w\":%.17g,\"outline_h\":%.17g,"
                        "\"read_s\":%.6f,\"run_s\":%.6f,\"in_legal\":%s,\"in_hpwl\":%.17g,\"in_ws_pct\":%.17g,"
                        "\"dt_edges\":%zu,\"added_edges\":%zu,\"edges_h\":%zu,\"edges_v\":%zu,\"cg_s\":%.6f,"
                        "\"iterations\":%d,\"accepted\":%d,\"init_w\":%.17g,\"init_h\":%.17g,"
                        "\"fixed_violation\":%.17g,\"leg_legal\":%s,\"leg_hpwl\":%.17g,\"leg_ws_pct\":%.17g,"
                        "\"leg_s\":%.6f,\"passes\":%zu,\"accepted_passes\":%d,\"moves\":%d,"
                        "\"rel_hpwl\":%.17g,\"rel_ws_pct\":%.17g,\"rel_s\":%.6f,\"realloc_accepted\":%d,"
                        "\"realloc_attempts\":%d,\"realloc_s\":%.6f}\n",
                        d.name.c_str(), opt.mode.c_str(), d.numModules(), d.nets.size(),
                        L.legal() ? "true" : "false", L.count, m.hpwl, m.wsPct, m.wsOutlinePct, m.actualW,
                        m.actualH, fp.W, fp.H, readTime, runTime, inL.legal() ? "true" : "false", inM.hpwl,
                        inM.wsPct, ls.cg.dtEdges, ls.cg.addedEdges, ls.cg.edgesH, ls.cg.edgesV, ls.cg.seconds,
                        ls.iterations, ls.accepted, ls.initW, ls.initH, ls.fixedViolation,
                        legLegal ? "true" : "false", legM.hpwl, legM.wsPct, legTime, rs.passes.size(),
                        rs.acceptedPasses, moves, relM.hpwl, relM.wsPct, rs.seconds, as.accepted, as.attempts,
                        as.seconds);
        } else {
            std::printf("%s: %d modules, %zu nets, %zu pads%s\n", d.name.c_str(), d.numModules(), d.nets.size(),
                        d.pads.size(), allSoft ? " (all soft)" : "");
            if (opt.mode != "eval") {
                std::printf("  input : %s  HPWL=%.1f  WS=%.2f%%  bbox=%.1fx%.1f\n", inL.legal() ? "LEGAL" : "ILLEGAL",
                            inM.hpwl, inM.wsPct, inM.actualW, inM.actualH);
                std::printf("  graph : rule %s, %zu Delaunay pairs, %zu edges added, %zu implied removed, Gh %zu / Gv %zu edges (%.3f s)\n",
                            cgRuleName(opt.leg.rule), ls.cg.dtEdges, ls.cg.addedEdges, ls.cg.removedEdges, ls.cg.edgesH, ls.cg.edgesV,
                            ls.cg.seconds);
                std::printf("  shape : %d iterations, %d accepted, packed %.1fx%.1f -> %.1fx%.1f%s\n", ls.iterations,
                            ls.accepted, ls.initW, ls.initH, ls.finalW, ls.finalH,
                            ls.fixedViolation > 0 ? "  (pre-placed modules violated)" : "");
                std::printf("  legal.: %s  HPWL=%.1f  WS=%.2f%%  (%.3f s)\n", legLegal ? "LEGAL" : "ILLEGAL", legM.hpwl,
                            legM.wsPct, legTime);
                for (size_t k = 0; k < rs.passes.size(); ++k) {
                    const RelocatePass& p = rs.passes[k];
                    char lim[32] = "";
                    if (p.maxMoves >= 0) std::snprintf(lim, sizeof(lim), " (limit %d)", p.maxMoves);
                    std::printf("  %s %zu: %d whitespaces, %d tries, %d moves%s -> %s  HPWL=%.1f  WS=%.2f%%%s  %s\n",
                                p.repair ? "repair" : "pass", k + 1, p.whitespaces, p.attempts, p.moves, lim,
                                p.moves == 0 ? "-" : p.legal ? "legal" : "ILLEGAL", p.hpwl, p.ws,
                                p.excess > 0 ? "  over outline" : "", p.accepted ? "accepted" : "discarded");
                }
                if (opt.mode == "full")
                    std::printf("  realloc: %d whitespaces, %d without filler, %d no gain, %d disconnected, "
                                "%d legalized, %d rejected, %d reshaped (%.3f s)\n",
                                as.whitespaces, as.noFiller, as.noGain, as.disconnected, as.attempts, as.rejected,
                                as.accepted, as.seconds);
                std::printf("  output:");
            }
            std::printf("  %s  HPWL=%.1f  WS=%.2f%%  (outline WS=%.2f%%)  bbox=%.1fx%.1f  outline=%.1fx%.1f\n",
                        L.legal() ? "LEGAL" : "ILLEGAL", m.hpwl, m.wsPct, m.wsOutlinePct, m.actualW, m.actualH,
                        fp.W, fp.H);
            for (const std::string& s : L.messages) std::printf("    %s\n", s.c_str());
            if (L.count > L.messages.size()) std::printf("    ... %zu violation(s) in total\n", L.count);
            std::printf("  time: read %.3f s, run %.3f s\n", readTime, runTime);
        }
        return L.legal() ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 2;
    }
}
