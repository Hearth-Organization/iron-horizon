#include "RayTracing.h"

#include <Atom/RHI/RHISystemInterface.h>
#include <AzCore/Settings/SettingsRegistry.h>

namespace IronHorizon::RayTracing
{
    bool IsOn()
    {
        // The same check the engine's probe grid makes before it ray traces.
        auto* rhi = AZ::RHI::RHISystemInterface::Get();
        const bool supported = rhi && rhi->GetRayTracingSupport() != AZ::RHI::MultiDevice::NoDevices;
        bool wanted = true;
        if (auto* registry = AZ::SettingsRegistry::Get())
        {
            registry->Get(wanted, "/IronHorizon/Graphics/RayTracing");
            registry->Set("/IronHorizon/Graphics/RayTracingSupported", supported); // for the settings menu
        }
        return supported && wanted;
    }
} // namespace IronHorizon::RayTracing
