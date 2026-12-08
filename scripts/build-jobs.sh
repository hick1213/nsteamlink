# Shared by the local build/setup/deploy entrypoints. Respect explicit user or
# CI resource limits; never silently expand them to all logical CPUs.
NSL_BUILD_JOBS="${NSL_BUILD_JOBS:-${CMAKE_BUILD_PARALLEL_LEVEL:-}}"
if [[ -z "$NSL_BUILD_JOBS" ]]; then
    if command -v nproc >/dev/null 2>&1; then
        NSL_BUILD_JOBS="$(nproc)"
    else
        NSL_BUILD_JOBS="$(getconf _NPROCESSORS_ONLN)"
    fi
fi
if [[ ! "$NSL_BUILD_JOBS" =~ ^[1-9][0-9]*$ ]]; then
    echo 'NSL_BUILD_JOBS must be a positive integer' >&2
    exit 2
fi
export NSL_BUILD_JOBS
