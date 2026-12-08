#include <moonbase/moonbase.hpp>

int main()
{
    moonbase::licensing_options options;
    options.endpoint = "https://example.invalid";
    options.product_id = "product";
    options.public_key = "invalid";
    (void)options;

    // The bundled ML-DSA verifier is the one compiled part of the package
    // (moonbase::mldsa): this only links when the package exports it.
    if (moonbase_mldsa44_verify(nullptr, 0, nullptr, 0, nullptr, 0, nullptr, 0) != -1
        || moonbase_mldsa65_verify(nullptr, 0, nullptr, 0, nullptr, 0, nullptr, 0) != -1) {
        return 1;
    }

    return moonbase::to_string(moonbase::platform::linux_os).empty() ? 1 : 0;
}
