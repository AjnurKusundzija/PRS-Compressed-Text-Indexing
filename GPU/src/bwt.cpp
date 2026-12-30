#include "internal.hpp"
namespace fm_index_gpu {
void IndexData::transform(Buffer words) {
    bwt = output("bwt", n);
    e.dispatch("bwt_gather", {words, sa, bwt}, e.blocks(n), n);
}
} // namespace fm_index_gpu
