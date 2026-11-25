#pragma once
#include <mutex>
// The installed HDF5 DLL is not thread-safe. All S-102/S-104 SDK calls in
// this Viewer use this one host gate; each module handle stays on its owner.
inline std::mutex& ViewerHdf5Gate() { static std::mutex gate; return gate; }
