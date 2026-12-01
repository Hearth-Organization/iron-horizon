
#include <AzCore/Serialization/SerializeContext.h>

#include "IronHorizonSystemComponent.h"

#include <IronHorizon/IronHorizonTypeIds.h>

namespace IronHorizon
{
    AZ_COMPONENT_IMPL(IronHorizonSystemComponent, "IronHorizonSystemComponent",
        IronHorizonSystemComponentTypeId);

    void IronHorizonSystemComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto serializeContext = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serializeContext->Class<IronHorizonSystemComponent, AZ::Component>()
                ->Version(0)
                ;
        }
    }

    void IronHorizonSystemComponent::GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided)
    {
        provided.push_back(AZ_CRC_CE("IronHorizonService"));
    }

    void IronHorizonSystemComponent::GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible)
    {
        incompatible.push_back(AZ_CRC_CE("IronHorizonService"));
    }

    void IronHorizonSystemComponent::GetRequiredServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& required)
    {
    }

    void IronHorizonSystemComponent::GetDependentServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& dependent)
    {
    }

    IronHorizonSystemComponent::IronHorizonSystemComponent()
    {
        if (IronHorizonInterface::Get() == nullptr)
        {
            IronHorizonInterface::Register(this);
        }
    }

    IronHorizonSystemComponent::~IronHorizonSystemComponent()
    {
        if (IronHorizonInterface::Get() == this)
        {
            IronHorizonInterface::Unregister(this);
        }
    }

    void IronHorizonSystemComponent::Init()
    {
    }

    void IronHorizonSystemComponent::Activate()
    {
        IronHorizonRequestBus::Handler::BusConnect();
    }

    void IronHorizonSystemComponent::Deactivate()
    {
        IronHorizonRequestBus::Handler::BusDisconnect();
    }
}
