// Copyright 2014 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <memory>
#include <unordered_map>
#include <vector>
#include <boost/serialization/export.hpp>
#include <boost/serialization/shared_ptr.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/version.hpp>
#include "core/hle/service/service.h"

namespace Core {
class System;
}

namespace Kernel {
class HLERequestContext;
class Semaphore;
} // namespace Kernel

namespace Service::SM {

/// Interface to "srv:" service
class SRV final : public ServiceFramework<SRV> {
public:
    explicit SRV(Core::System& system);
    ~SRV();

    class ThreadCallback;

private:
    void RegisterClient(Kernel::HLERequestContext& ctx);
    void EnableNotification(Kernel::HLERequestContext& ctx);
    void GetServiceHandle(Kernel::HLERequestContext& ctx);
    void Subscribe(Kernel::HLERequestContext& ctx);
    void Unsubscribe(Kernel::HLERequestContext& ctx);
    void ReceiveNotification(Kernel::HLERequestContext& ctx);
    void PublishToSubscriber(Kernel::HLERequestContext& ctx);
    void RegisterService(Kernel::HLERequestContext& ctx);

    struct NotificationState {
        u32 process_id{};
        std::shared_ptr<Kernel::Semaphore> semaphore;
        std::vector<u32> subscriptions;
        std::vector<u32> pending;

        template <class Archive>
        void serialize(Archive& ar, const unsigned int) {
            ar & process_id;
            ar & semaphore;
            ar & subscriptions;
            ar & pending;
        }
    };

    NotificationState* FindNotificationState(Kernel::HLERequestContext& ctx);
    void RemoveExitedNotificationStates(Kernel::KernelSystem& kernel);

    Core::System& system;
    std::shared_ptr<Kernel::Semaphore> notification_semaphore; // Legacy save-state field.
    std::unordered_map<std::string, std::shared_ptr<Kernel::Event>> get_service_handle_delayed_map;
    std::vector<NotificationState> notification_states;

    template <class Archive>
    void serialize(Archive& ar, const unsigned int);
    friend class boost::serialization::access;
};

} // namespace Service::SM

SERVICE_CONSTRUCT(Service::SM::SRV)
BOOST_CLASS_EXPORT_KEY(Service::SM::SRV)
BOOST_CLASS_EXPORT_KEY(Service::SM::SRV::ThreadCallback)
BOOST_CLASS_VERSION(Service::SM::SRV, 1)
