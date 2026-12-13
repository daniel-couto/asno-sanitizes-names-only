// Standalone consumer example: no PowerToys internal headers, binaries or registration.
// A real PowerRename adapter should translate its item model into this pure-name contract
// and show returned proposals in its existing preview. It must not enable cleanup.
#include "public_api.h"
#include <cstring>
#include <iostream>

int main() {
    constexpr auto names = R"json([{"name":"AÇÃO  -  Final!!.PDF","directory":false}])json";
    asno_buffer_v1 result{};
    auto status = asno_transform_v1(names, std::strlen(names), nullptr, 0, &result);
    if (result.data)
        std::cout.write(result.data, result.size);
    std::cout << '\n';
    asno_release_buffer_v1(&result);
    return status;
}
