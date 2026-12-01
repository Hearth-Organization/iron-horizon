
#pragma once

#include <IronHorizon/IronHorizonTypeIds.h>

#include <AzCore/EBus/EBus.h>
#include <AzCore/Interface/Interface.h>

namespace IronHorizon
{
    class IronHorizonRequests
    {
    public:
        AZ_RTTI(IronHorizonRequests, IronHorizonRequestsTypeId);
        virtual ~IronHorizonRequests() = default;
        // Put your public methods here
    };

    class IronHorizonBusTraits
        : public AZ::EBusTraits
    {
    public:
        //////////////////////////////////////////////////////////////////////////
        // EBusTraits overrides
        static constexpr AZ::EBusHandlerPolicy HandlerPolicy = AZ::EBusHandlerPolicy::Single;
        static constexpr AZ::EBusAddressPolicy AddressPolicy = AZ::EBusAddressPolicy::Single;
        //////////////////////////////////////////////////////////////////////////
    };

    using IronHorizonRequestBus = AZ::EBus<IronHorizonRequests, IronHorizonBusTraits>;
    using IronHorizonInterface = AZ::Interface<IronHorizonRequests>;

} // namespace IronHorizon
