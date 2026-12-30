// Blelloch scan. All lanes participate, including the padded tail.
shared uint s[W];
void main() {
    uint i = idx, t = lane;
    s[t] = i < n ? a[i] : 0;
    barrier();
    for (uint d = 1; d < W; d *= 2) {
        uint j = (t + 1) * 2 * d - 1;
        if (j < W)
            s[j] += s[j - d];
        barrier();
    }
    if (t == 0) {
        totals[group] = s[W - 1];
        s[W - 1] = 0;
    }
    barrier();
    for (uint d = W / 2; d > 0; d /= 2) {
        uint j = (t + 1) * 2 * d - 1;
        if (j < W) {
            uint x = s[j - d];
            s[j - d] = s[j];
            s[j] += x;
        }
        barrier();
    }
    if (i < n)
        b[i] = s[t];
}
