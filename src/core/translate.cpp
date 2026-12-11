#include "translate.h"

namespace img {

namespace {
TranslateFn translator = nullptr;
}

void setTranslator(TranslateFn fn) { translator = fn; }

std::string translate(const char* context, const char* text) { return translator ? translator(context, text) : std::string(text); }

std::string arg(std::string text, const std::string& value)
{
    // Plus petit numéro présent, comme QString::arg
    for (char n = '1'; n <= '9'; ++n) {
        const std::string mark{'%', n};
        if (text.find(mark) == std::string::npos) continue;
        for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + value.size())) text.replace(at, 2, value);
        return text;
    }
    return text;
}

} // namespace img
