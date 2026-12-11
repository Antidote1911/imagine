#include "maxflow.h"

#include <algorithm>

namespace img {

MaxFlowGraph::MaxFlowGraph(size_t nodes, size_t edgesHint)
    : first_(nodes, kNone), tr_(nodes, 0), parent_(nodes, kNone), sink_(nodes, 0), ts_(nodes, 0), dist_(nodes, 0), nextActive_(nodes, kNone),
      active_(nodes, 0)
{
    arcs_.reserve(edgesHint * 2);
}

void MaxFlowGraph::addTerminal(size_t node, float toSource, float toSink)
{
    // Comme Kolmogorov : la partie commune passe directement dans le flot
    float s = toSource, t = toSink;
    const float delta = tr_[node];
    if (delta > 0) s += delta;
    else t -= delta;
    flow_ += std::min(s, t);
    tr_[node] = s - t;
}

void MaxFlowGraph::addEdge(size_t i, size_t j, float capIJ, float capJI)
{
    const auto a = static_cast<uint32_t>(arcs_.size());
    arcs_.push_back({static_cast<uint32_t>(j), first_[i], a + 1, capIJ});
    arcs_.push_back({static_cast<uint32_t>(i), first_[j], a, capJI});
    first_[i] = a;
    first_[j] = a + 1;
}

void MaxFlowGraph::setActive(uint32_t i)
{
    if (active_[i]) return;
    active_[i] = 1;
    nextActive_[i] = kNone;
    if (queueLast_ == kNone) queueFirst_ = i;
    else nextActive_[queueLast_] = i;
    queueLast_ = i;
}

uint32_t MaxFlowGraph::nextActive()
{
    while (queueFirst_ != kNone) {
        const uint32_t i = queueFirst_;
        queueFirst_ = nextActive_[i];
        if (queueFirst_ == kNone) queueLast_ = kNone;
        active_[i] = 0;
        if (parent_[i] != kNone) return i;
    }
    return kNone;
}

void MaxFlowGraph::augment(uint32_t middle)
{
    // Goulot : l'arc du milieu, les arcs vers la source, puis ceux vers le puits
    float bottleneck = arcs_[middle].cap;
    uint32_t i = arcs_[arcs_[middle].sister].head;
    for (;;) {
        const uint32_t a = parent_[i];
        if (a == kTerminal) break;
        bottleneck = std::min(bottleneck, arcs_[arcs_[a].sister].cap);
        i = arcs_[a].head;
    }
    bottleneck = std::min(bottleneck, tr_[i]);
    i = arcs_[middle].head;
    for (;;) {
        const uint32_t a = parent_[i];
        if (a == kTerminal) break;
        bottleneck = std::min(bottleneck, arcs_[a].cap);
        i = arcs_[a].head;
    }
    bottleneck = std::min(bottleneck, -tr_[i]);

    const auto orphan = [this](uint32_t node) {
        parent_[node] = kOrphan;
        orphans_.push_back(node);
    };
    arcs_[arcs_[middle].sister].cap += bottleneck;
    arcs_[middle].cap -= bottleneck;
    i = arcs_[arcs_[middle].sister].head;
    for (;;) {
        const uint32_t a = parent_[i];
        if (a == kTerminal) break;
        arcs_[a].cap += bottleneck;
        arcs_[arcs_[a].sister].cap -= bottleneck;
        if (arcs_[arcs_[a].sister].cap <= 0) orphan(i);
        i = arcs_[a].head;
    }
    tr_[i] -= bottleneck;
    if (tr_[i] <= 0) orphan(i);
    i = arcs_[middle].head;
    for (;;) {
        const uint32_t a = parent_[i];
        if (a == kTerminal) break;
        arcs_[arcs_[a].sister].cap += bottleneck;
        arcs_[a].cap -= bottleneck;
        if (arcs_[a].cap <= 0) orphan(i);
        i = arcs_[a].head;
    }
    tr_[i] += bottleneck;
    if (tr_[i] >= 0) orphan(i);
    flow_ += bottleneck;
}

// Distance au terminal par la chaîne des parents depuis j (kNone si elle passe par un orphelin)
namespace {
constexpr uint32_t kInfinite = UINT32_MAX;
}

void MaxFlowGraph::processSourceOrphan(uint32_t i)
{
    uint32_t best = kNone, bestDist = kInfinite;
    for (uint32_t a0 = first_[i]; a0 != kNone; a0 = arcs_[a0].next) {
        if (arcs_[arcs_[a0].sister].cap <= 0) continue;
        uint32_t j = arcs_[a0].head;
        if (sink_[j] || parent_[j] == kNone) continue;
        uint32_t d = 0;
        for (;;) {
            if (ts_[j] == time_) {
                d += dist_[j];
                break;
            }
            const uint32_t a = parent_[j];
            ++d;
            if (a == kTerminal) {
                ts_[j] = time_;
                dist_[j] = 1;
                break;
            }
            if (a == kOrphan) {
                d = kInfinite;
                break;
            }
            j = arcs_[a].head;
        }
        if (d == kInfinite) continue;
        if (d < bestDist) {
            best = a0;
            bestDist = d;
        }
        for (j = arcs_[a0].head; ts_[j] != time_; j = arcs_[parent_[j]].head) {
            ts_[j] = time_;
            dist_[j] = d--;
        }
    }
    if (best != kNone) {
        parent_[i] = best;
        ts_[i] = time_;
        dist_[i] = bestDist + 1;
        return;
    }
    for (uint32_t a0 = first_[i]; a0 != kNone; a0 = arcs_[a0].next) {
        const uint32_t j = arcs_[a0].head;
        const uint32_t a = parent_[j];
        if (sink_[j] || a == kNone) continue;
        if (arcs_[arcs_[a0].sister].cap > 0) setActive(j);
        if (a != kTerminal && a != kOrphan && arcs_[a].head == i) {
            parent_[j] = kOrphan;
            orphans_.push_back(j);
        }
    }
    parent_[i] = kNone;
}

void MaxFlowGraph::processSinkOrphan(uint32_t i)
{
    uint32_t best = kNone, bestDist = kInfinite;
    for (uint32_t a0 = first_[i]; a0 != kNone; a0 = arcs_[a0].next) {
        if (arcs_[a0].cap <= 0) continue;
        uint32_t j = arcs_[a0].head;
        if (!sink_[j] || parent_[j] == kNone) continue;
        uint32_t d = 0;
        for (;;) {
            if (ts_[j] == time_) {
                d += dist_[j];
                break;
            }
            const uint32_t a = parent_[j];
            ++d;
            if (a == kTerminal) {
                ts_[j] = time_;
                dist_[j] = 1;
                break;
            }
            if (a == kOrphan) {
                d = kInfinite;
                break;
            }
            j = arcs_[a].head;
        }
        if (d == kInfinite) continue;
        if (d < bestDist) {
            best = a0;
            bestDist = d;
        }
        for (j = arcs_[a0].head; ts_[j] != time_; j = arcs_[parent_[j]].head) {
            ts_[j] = time_;
            dist_[j] = d--;
        }
    }
    if (best != kNone) {
        parent_[i] = best;
        ts_[i] = time_;
        dist_[i] = bestDist + 1;
        return;
    }
    for (uint32_t a0 = first_[i]; a0 != kNone; a0 = arcs_[a0].next) {
        const uint32_t j = arcs_[a0].head;
        const uint32_t a = parent_[j];
        if (!sink_[j] || a == kNone) continue;
        if (arcs_[a0].cap > 0) setActive(j);
        if (a != kTerminal && a != kOrphan && arcs_[a].head == i) {
            parent_[j] = kOrphan;
            orphans_.push_back(j);
        }
    }
    parent_[i] = kNone;
}

double MaxFlowGraph::maxflow()
{
    const auto n = static_cast<uint32_t>(first_.size());
    for (uint32_t i = 0; i < n; ++i) {
        if (tr_[i] > 0) {
            sink_[i] = 0;
            parent_[i] = kTerminal;
            setActive(i);
            ts_[i] = 0;
            dist_[i] = 1;
        } else if (tr_[i] < 0) {
            sink_[i] = 1;
            parent_[i] = kTerminal;
            setActive(i);
            ts_[i] = 0;
            dist_[i] = 1;
        } else {
            parent_[i] = kNone;
        }
    }
    uint32_t current = kNone;
    for (;;) {
        uint32_t i = current;
        if (i != kNone && parent_[i] == kNone) i = kNone;
        if (i == kNone) {
            i = nextActive();
            if (i == kNone) break;
        }
        current = kNone;
        // Croissance : un arc du milieu relie les deux arbres
        uint32_t middle = kNone;
        if (!sink_[i]) {
            for (uint32_t a = first_[i]; a != kNone; a = arcs_[a].next) {
                if (arcs_[a].cap <= 0) continue;
                const uint32_t j = arcs_[a].head;
                if (parent_[j] == kNone) {
                    sink_[j] = 0;
                    parent_[j] = arcs_[a].sister;
                    ts_[j] = ts_[i];
                    dist_[j] = dist_[i] + 1;
                    setActive(j);
                } else if (sink_[j]) {
                    middle = a;
                    break;
                } else if (ts_[j] <= ts_[i] && dist_[j] > dist_[i]) {
                    parent_[j] = arcs_[a].sister;
                    ts_[j] = ts_[i];
                    dist_[j] = dist_[i] + 1;
                }
            }
        } else {
            for (uint32_t a = first_[i]; a != kNone; a = arcs_[a].next) {
                if (arcs_[arcs_[a].sister].cap <= 0) continue;
                const uint32_t j = arcs_[a].head;
                if (parent_[j] == kNone) {
                    sink_[j] = 1;
                    parent_[j] = arcs_[a].sister;
                    ts_[j] = ts_[i];
                    dist_[j] = dist_[i] + 1;
                    setActive(j);
                } else if (!sink_[j]) {
                    middle = arcs_[a].sister;
                    break;
                } else if (ts_[j] <= ts_[i] && dist_[j] > dist_[i]) {
                    parent_[j] = arcs_[a].sister;
                    ts_[j] = ts_[i];
                    dist_[j] = dist_[i] + 1;
                }
            }
        }
        ++time_;
        if (middle == kNone) continue;
        current = i; // le nœud reste actif : il peut encore relier les arbres
        augment(middle);
        // Adoption des orphelins
        while (!orphans_.empty()) {
            const uint32_t o = orphans_.back();
            orphans_.pop_back();
            if (sink_[o]) processSinkOrphan(o);
            else processSourceOrphan(o);
        }
    }
    return flow_;
}

bool MaxFlowGraph::inSource(size_t node) const
{
    return parent_[node] != kNone && !sink_[node];
}

} // namespace img
