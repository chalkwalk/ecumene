// Binding 0 of set 2 in every kernel (src/core/gpu.hpp): the face a face
// kernel is writing and its size, or for a kernel over items, their count.
layout(set = 2, binding = 0) uniform Dispatch {
    int face;
    int size;
    uint count;
};
