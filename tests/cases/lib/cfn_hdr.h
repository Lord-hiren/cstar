/* fixture for cfn_local_header: a local header that includes another */
#include "cfn_hdr_inner.h"
static inline int64_t hdr_scale(int64_t x) { return x * HDR_FACTOR; }
