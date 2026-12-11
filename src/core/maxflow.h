// Coupe minimale d'un graphe (Boykov et Kolmogorov, « An Experimental Comparison of Min-Cut/Max-Flow Algorithms
// for Energy Minimization in Vision », PAMI 2004) : arbres de recherche depuis la source et le puits, réutilisés
// d'une augmentation à l'autre. Sert à la sélection rapide.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace img {

class MaxFlowGraph {
public:
    explicit MaxFlowGraph(size_t nodes, size_t edgesHint = 0);
    // Capacités vers la source et vers le puits (s'ajoutent à celles déjà données)
    void addTerminal(size_t node, float toSource, float toSink);
    // Arête dans les deux sens : capacité de i vers j et de j vers i
    void addEdge(size_t i, size_t j, float capIJ, float capJI);
    double maxflow();
    // Après maxflow : le nœud est du côté de la source (premier plan)
    bool inSource(size_t node) const;

private:
    struct Arc {
        uint32_t head, next, sister;
        float cap;
    };
    static constexpr uint32_t kNone = UINT32_MAX;
    static constexpr uint32_t kTerminal = UINT32_MAX - 1; // parent : lien direct avec un terminal
    static constexpr uint32_t kOrphan = UINT32_MAX - 2;

    void setActive(uint32_t i);
    uint32_t nextActive();
    void augment(uint32_t middle);
    void processSourceOrphan(uint32_t i);
    void processSinkOrphan(uint32_t i);

    std::vector<uint32_t> first_;   // premier arc de chaque nœud
    std::vector<Arc> arcs_;
    std::vector<float> tr_;         // capacité résiduelle vers le terminal (> 0 : source, < 0 : puits)
    std::vector<uint32_t> parent_;  // arc vers le parent, kTerminal ou kNone
    std::vector<uint8_t> sink_;     // arbre du puits
    std::vector<uint32_t> ts_, dist_; // horodatage et distance au terminal (heuristique des orphelins)
    std::vector<uint32_t> nextActive_;
    std::vector<uint8_t> active_;
    std::vector<uint32_t> orphans_;
    uint32_t queueFirst_ = kNone, queueLast_ = kNone;
    uint32_t time_ = 0;
    double flow_ = 0;
};

} // namespace img
