layout(local_size_x = W) in;
layout(push_constant) uniform Params { uint base, n, k, shift, m, h; };
#define lane gl_LocalInvocationID.x
#define group (base + gl_WorkGroupID.x)
#define idx (group * W + lane)
uint getByte(uint word, uint i) { return (word >> ((i % 4) * 8)) & 255; }
