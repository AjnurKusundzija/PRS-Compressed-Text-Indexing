# Generates a reproducible random DNA text: A, C, G, T drawn uniformly, no
# newlines. The same size and seed always produce the identical file, so the
# measurement input can be recreated on another machine.
#
# Example (the input used in docs/openmp):
#   python scripts\generate_random_dna.py "testing files\random-100MB\random-100MB.txt" 100000000 20261206
import os
import random
import sys

if len(sys.argv) != 4:
    sys.exit("Usage: generate_random_dna.py <output path> <size in bytes> <seed>")
path, size, seed = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])

# Each random byte selects one of the four letters by its two lowest bits.
table = bytes(b"ACGT"[value & 3] for value in range(256))
generator = random.Random(seed)
os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
with open(path, "wb") as out:
    chunk = 1 << 24
    written = 0
    while written < size:
        count = min(chunk, size - written)
        out.write(generator.randbytes(count).translate(table))
        written += count
