#include "gpu_device.h"

#include "ne/rhi/agility_sdk.h"

#include <memory>

NE_AGILITY_SDK_EXPORTS()

namespace ne::test
{
    namespace
    {
        struct shared_gpu
        {
            std::unique_ptr<rhi::device> device;
            std::string error;
        };

        shared_gpu& shared()
        {
            static shared_gpu made = [] {
                shared_gpu out;
                auto created = rhi::device::create();
                if( created )
                {
                    out.device = std::move( created ).value();
                }
                else
                {
                    out.error = created.error().message;
                }
                return out;
            }();
            return made;
        }
    }

    rhi::device* gpu() { return shared().device.get(); }
    const std::string& gpu_error() { return shared().error; }
}
