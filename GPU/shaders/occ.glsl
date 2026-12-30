uint occ(uint s, uint end) {
    uint a = columns[2 * s], l = a, r = a + columns[2 * s + 1];
    while (l < r) {
        uint j = (l + r) / 2;
        if (entries[3 * j] < end)
            l = j + 1;
        else
            r = j;
    }
    if (l == a)
        return 0;
    uint i = 3 * (l - 1);
    return entries[i + 2] + min(entries[i + 1], end - entries[i]);
}
