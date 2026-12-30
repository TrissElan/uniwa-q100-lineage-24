#include <cstddef>
#include <cstdint>

extern "C" {
void _ZN9keymaster16AndroidKeymasterC1EPNS_16KeymasterContextEmi(
        void* self, void* context, size_t operation_table_size, int32_t message_version);

void _ZN9keymaster16AndroidKeymasterC1EPNS_16KeymasterContextEmj(
        void* self, void* context, size_t operation_table_size, uint32_t message_version) {
    _ZN9keymaster16AndroidKeymasterC1EPNS_16KeymasterContextEmi(
            self, context, operation_table_size, static_cast<int32_t>(message_version));
}
}
