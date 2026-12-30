include(FetchContent)
find_package(Vulkan REQUIRED)
find_program(GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(KOMPUTE_OPT_INSTALL OFF CACHE BOOL "")
set(KOMPUTE_OPT_BUILD_TESTS OFF CACHE BOOL "")
set(KOMPUTE_OPT_USE_BUILT_IN_VULKAN_HEADER ON CACHE BOOL "" FORCE)
set(KOMPUTE_OPT_DISABLE_VULKAN_VERSION_CHECK ON CACHE BOOL "" FORCE)
FetchContent_Declare(vulkan_header GIT_REPOSITORY https://github.com/KhronosGroup/Vulkan-Headers.git GIT_TAG v1.3.231 GIT_SHALLOW TRUE)
set(KOMPUTE_OPT_LOG_LEVEL Off CACHE STRING "")
FetchContent_Declare(fmt GIT_REPOSITORY https://github.com/fmtlib/fmt.git GIT_TAG 10.1.1 GIT_SHALLOW TRUE)
FetchContent_Declare(kompute GIT_REPOSITORY https://github.com/KomputeProject/kompute.git
    GIT_TAG f3c7bd02fbe5fcd27b3810ec585176c59083d373)
FetchContent_MakeAvailable(kompute)



# v0.9.0 does not reset timestamp queries or allow command buffer reuse.
# Compile adapted copies in the binary tree, keeping fetched sources pristine.
get_target_property(sources kompute SOURCES)
target_compile_definitions(kompute PUBLIC $<$<NOT:$<CONFIG:Debug>>:KOMPUTE_DISABLE_VK_DEBUG_LAYERS=1>)
foreach(unit Sequence Manager Tensor Algorithm)
    file(READ "${kompute_SOURCE_DIR}/src/${unit}.cpp" code)
    if(unit STREQUAL "Sequence")
        string(REPLACE "vk::CommandPoolCreateFlags()" "vk::CommandPoolCreateFlagBits::eResetCommandBuffer" code "${code}")
        string(REPLACE "// latch the first timestamp" "if(timestampQueryPool) mCommandBuffer->resetQueryPool(*timestampQueryPool,0,1025);
    // latch the first timestamp" code "${code}")
        string(REPLACE "this->mComputeQueue->submit(1, &submitInfo, this->mFence);" "mComputeQueue->submit(submitInfo,mFence);" code "${code}")
        string(REPLACE "if (result == vk::Result::eTimeout)" "if(result != vk::Result::eSuccess) throw std::runtime_error(\"Kompute fence failed\");
    if (result == vk::Result::eTimeout)" code "${code}")
    elseif(unit STREQUAL "Algorithm")
        string(REPLACE "//     free(this->mPushConstantsData);" "free(mPushConstantsData); mPushConstantsData=nullptr;" code "${code}")
    elseif(unit STREQUAL "Manager")
        string(REPLACE "VkDebugReportFlagsEXT /*flags*/" "VkDebugReportFlagsEXT flags" code "${code}")
        string(REPLACE "const char* /*pMessage*/" "const char* pMessage" code "${code}")
        string(REPLACE "    return VK_FALSE;" "    if(flags & VK_DEBUG_REPORT_ERROR_BIT_EXT){fprintf(stderr, \"%s\", pMessage); std::abort();}
    return VK_FALSE;" code "${code}")
    else()
        string(REPLACE "this->mDevice->allocateMemory(&memoryAllocateInfo, nullptr, memory.get());"
            "*memory = mDevice->allocateMemory(memoryAllocateInfo);" code "${code}")
        # Prefer cached coherent mappings for host rank and locate reads.
        string(REPLACE "memoryTypeIndexFound = true;
                break;" "memoryTypeIndexFound = true;
                if (!(memoryPropertyFlags & vk::MemoryPropertyFlagBits::eHostVisible) ||
                    (memoryProperties.memoryTypes[i].propertyFlags & vk::MemoryPropertyFlagBits::eHostCached)) break;" code "${code}")
        string(REPLACE "vk::MemoryAllocateInfo memoryAllocateInfo" "static thread_local uint32_t seen=0;
    if(!(seen & (1u<<memoryTypeIndex))){
        seen |= 1u<<memoryTypeIndex;
        fprintf(stderr,\"Kompute memory type %u flags %u\\n\",memoryTypeIndex,unsigned(memoryProperties.memoryTypes[memoryTypeIndex].propertyFlags));
    }
    vk::MemoryAllocateInfo memoryAllocateInfo" code "${code}")
    endif()
    file(CONFIGURE OUTPUT "${unit}.cpp" CONTENT "${code}" @ONLY)
    list(REMOVE_ITEM sources "${unit}.cpp")
    list(APPEND sources "${CMAKE_CURRENT_BINARY_DIR}/${unit}.cpp")
endforeach()
set_property(TARGET kompute PROPERTY SOURCES "${sources}")
file(GLOB shaders CONFIGURE_DEPENDS shaders/*.comp)
file(GLOB includes CONFIGURE_DEPENDS shaders/*.glsl)
foreach(shader IN LISTS shaders)
    get_filename_component(name "${shader}" NAME_WE)
    foreach(width 128 256)
        set(out "${CMAKE_CURRENT_BINARY_DIR}/${name}${width}.spv")
        add_custom_command(OUTPUT "${out}" COMMAND "${GLSLC}" -O -DW=${width}u "${shader}" -o "${out}"
            DEPENDS "${shader}" ${includes} VERBATIM)
        list(APPEND binaries "${out}")
    endforeach()
endforeach()
add_custom_target(gpu_shaders DEPENDS ${binaries})
add_library(fm_index_gpu src/gpu_context.cpp src/buffer_pool.cpp src/suffix_array.cpp
    src/bwt.cpp src/rle.cpp src/fm_index.cpp src/query.cpp src/v2.cpp src/v2_queries.cpp src/v3.cpp)
set_target_properties(fm_index_gpu PROPERTIES UNITY_BUILD ON)
add_dependencies(fm_index_gpu gpu_shaders)
target_compile_definitions(fm_index_gpu PRIVATE SPV_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(fm_index_gpu PUBLIC include)
target_link_libraries(fm_index_gpu PRIVATE kompute)
if(BUILD_TESTING)
    foreach(test gpu_primitives_tests gpu_fm_index_tests gpu_v2_tests gpu_v3_tests)
        add_executable(${test} tests/${test}.cpp)
        target_include_directories(${test} PRIVATE src)
        target_link_libraries(${test} PRIVATE fm_index_gpu fm_index kompute)
        copy_compiler_runtime(${test})
        add_test(NAME ${test} COMMAND ${test})
        set_tests_properties(${test} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()
endif()


add_executable(gpu_benchmark benchmarks/main.cpp)
target_compile_definitions(gpu_benchmark PRIVATE GPU_RUN)
target_include_directories(gpu_benchmark PRIVATE src)
target_link_libraries(gpu_benchmark PRIVATE fm_index_gpu kompute)
copy_compiler_runtime(gpu_benchmark)

if(WIN32)
    add_executable(gpu_profile benchmarks/profile.cpp)
    target_compile_definitions(gpu_profile PRIVATE GPU_RUN)
    target_include_directories(gpu_profile PRIVATE src)
    target_link_libraries(gpu_profile PRIVATE fm_index_gpu kompute)
    copy_compiler_runtime(gpu_profile)
endif()
