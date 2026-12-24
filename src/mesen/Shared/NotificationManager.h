#pragma once
#include "pch.h"
#include "Shared/Interfaces/INotificationListener.h"

class NotificationManager
{
public:
	void RegisterNotificationListener(shared_ptr<INotificationListener> listener) {}
	void SendNotification(ConsoleNotificationType type, void* parameter = nullptr) {}
};
