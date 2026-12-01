#include <AzCore/Memory/SystemAllocator.h>
#include <AzCore/Module/Module.h>

#include "IronHorizonSystemComponent.h"
#include "Game/TestLineComponent.h"

#include <IronHorizon/IronHorizonTypeIds.h>

namespace IronHorizon
{
    class IronHorizonModule
        : public AZ::Module
    {
    public:
        AZ_RTTI(IronHorizonModule, IronHorizonModuleTypeId, AZ::Module);
        AZ_CLASS_ALLOCATOR(IronHorizonModule, AZ::SystemAllocator);

        IronHorizonModule()
            : AZ::Module()
        {
            m_descriptors.insert(m_descriptors.end(), {
                IronHorizonSystemComponent::CreateDescriptor(),
                TestLineComponent::CreateDescriptor(),
            });
        }

        AZ::ComponentTypeList GetRequiredSystemComponents() const override
        {
            return AZ::ComponentTypeList{
                azrtti_typeid<IronHorizonSystemComponent>(),
            };
        }
    };
}// namespace IronHorizon

#if defined(O3DE_GEM_NAME)
AZ_DECLARE_MODULE_CLASS(AZ_JOIN(Gem_, O3DE_GEM_NAME), IronHorizon::IronHorizonModule)
#else
AZ_DECLARE_MODULE_CLASS(Gem_IronHorizon, IronHorizon::IronHorizonModule)
#endif
