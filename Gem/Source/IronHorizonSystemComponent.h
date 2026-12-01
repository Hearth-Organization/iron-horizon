
#pragma once

#include <AzCore/Component/Component.h>

#include <IronHorizon/IronHorizonBus.h>

namespace IronHorizon
{
    class IronHorizonSystemComponent
        : public AZ::Component
        , protected IronHorizonRequestBus::Handler
    {
    public:
        AZ_COMPONENT_DECL(IronHorizonSystemComponent);

        static void Reflect(AZ::ReflectContext* context);

        static void GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided);
        static void GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible);
        static void GetRequiredServices(AZ::ComponentDescriptor::DependencyArrayType& required);
        static void GetDependentServices(AZ::ComponentDescriptor::DependencyArrayType& dependent);

        IronHorizonSystemComponent();
        ~IronHorizonSystemComponent();

    protected:
        ////////////////////////////////////////////////////////////////////////
        // IronHorizonRequestBus interface implementation

        ////////////////////////////////////////////////////////////////////////

        ////////////////////////////////////////////////////////////////////////
        // AZ::Component interface implementation
        void Init() override;
        void Activate() override;
        void Deactivate() override;
        ////////////////////////////////////////////////////////////////////////
    };
}
