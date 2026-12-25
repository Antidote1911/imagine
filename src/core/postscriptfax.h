#pragma once

// Télécopie (CCITTFaxDecode) : groupes 3 et 4, ligne par ligne

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace img::ps {

struct FaxParams {
    int64_t k = 0; // < 0 : groupe 4 ; 0 : une dimension ; > 0 : groupe 3 à deux dimensions
    size_t columns = 1728, rows = 0;
    bool blackIs1 = false, byteAlign = false, endOfBlock = true;
};

class Fax {
public:
    explicit Fax(const FaxParams& p);
    // Une ligne de plus dans out ; faux à la fin des données ou au premier code abîmé
    bool row(const std::function<int()>& next, std::string& out);
    std::string rest() const; // octets lus d'avance, qui ne sont pas à la télécopie
    size_t memory() const { return 2 * (ref_.capacity() + cur_.capacity()) * sizeof(uint32_t); }

private:
    uint32_t peek(const std::function<int()>& next, int n);
    void skip(int n) { have_ -= n; }
    int run(const std::function<int()>& next, bool black); // -1 : code inconnu
    bool line1(const std::function<int()>& next);
    bool line2(const std::function<int()>& next);

    FaxParams p_;
    std::vector<uint32_t> ref_, cur_; // où la couleur change, dans la ligne du dessus et dans celle-ci
    uint64_t bits_ = 0;
    int have_ = 0;
    int past_ = 0; // bits nuls ajoutés après la fin
    size_t done_ = 0;
};

} // namespace img::ps
