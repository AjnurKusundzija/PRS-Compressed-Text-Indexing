uint digit(uint row) {
    uint i = sa[row];
    return i < n - k ? (rank[i + k] >> shift) & 255 : 0;
}
