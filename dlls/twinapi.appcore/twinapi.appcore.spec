# Windows 10 exports these by ordinal only
1 stdcall -noname CoreRegisterApplicationService(ptr ptr)
2 stdcall -noname CoreQueryApplicationService(long ptr ptr ptr)
3 stdcall -noname CoreIsApplicationServiceSupported(long ptr)
4 stdcall -noname CoreUnregisterApplicationService(ptr)
5 stdcall -noname CoreUnregisterAllApplicationServices()
6 stdcall -noname CoreRegisterWindowService(ptr ptr ptr)
7 stdcall -noname CoreQueryWindowService(ptr ptr ptr ptr)
8 stdcall -noname CoreIsWindowServiceSupported(ptr ptr)
9 stdcall -noname CoreUnregisterWindowService(ptr ptr)
10 stdcall -noname CoreUnregisterAllWindowServices(ptr)
11 stdcall -noname CoreEnumWindowServices(ptr ptr ptr)
12 stdcall -noname IsImmersiveWindow(ptr)

@ stub ValidateSystemShutdown
@ stub BiActivateWorkItemForUser
@ stub BiChangeApplicationStateForPackageName
@ stub BiChangeApplicationStateForPackageNameForUser
@ stub BiChangeApplicationStateForPsmKey
@ stub BiChangeApplicationStateForPsmKeyForUser
@ stdcall BiChangeSessionState()
@ stub BiChangeUserState
@ stub BiEnumerateWorkItemsForPackageNameAndUser
@ stub BiGetActiveBackgroundTasksEvent
@ stub BiGetActiveBackgroundTasksEventForUser
@ stub BiGetCancellationTimeoutInMs
@ stub BiIsApplicationTerminateSensitive
@ stub BiIsApplicationTerminateSensitiveForUser
@ stub BiNotifyNewSession
@ stdcall BiNotifyNewSessionComplete()
@ stub BiNotifyNewUser
@ stub BiPlmFreeMemory
@ stub BiPtActivateDeferredWorkItem
@ stub BiPtActivateInBackground
@ stub BiPtActivateInBackgroundEx
@ stub BiPtActivateWorkItem
@ stub BiPtAssociateActivationProxy
@ stdcall BiPtAssociateApplicationEntryPoint()
@ stub BiPtAssociateApplicationExtensionClass
@ stub BiPtCancelWorkItem
@ stub BiPtCancelWorkItemEx
@ stub BiPtCreateEvent
@ stub BiPtCreateEventForApp
@ stub BiPtCreateEventForPackageName
@ stub BiPtDeleteEvent
@ stub BiPtDisableWorkItem
@ stub BiPtDisassociateWorkItem
@ stub BiPtDisassociateWorkItemEx
@ stub BiPtEnableWorkItem
@ stub BiPtEnumerateBrokeredEvents
@ stub BiPtEnumerateBrokeredEventsEx
@ stdcall BiPtEnumerateWorkItemsForPackageName()
@ stub BiPtEnumerateWorkItemsForPackageNameEx
@ stdcall BiPtFreeMemory()
@ stub BiPtGetStatusStateNameFromBrokerEventId
@ stub BiPtQueryBrokerEventId
@ stub BiPtQueryBrokeredEvent
@ stub BiPtQuerySystemStateBroadcastChannels
@ stdcall BiPtQueryWorkItem()
@ stub BiPtQueryWorkItemEx
@ stub BiPtQueryWorkItemStatusStateName
@ stub BiPtSignalEvent
@ stub BiPtSignalEventEx
@ stub BiPtSignalMultipleEvents
@ stub BiPtSignalTriggerEvent
@ stub BiPtSignalTriggerEventEx
@ stub BiQueryWorkItemForUser
@ stub BiResetActiveSessionForPackage
@ stub BiResetActiveUserForPackage
@ stub BiSetActiveSessionForPackage
@ stub BiSetActiveUserForPackage
@ stub BiTerminateApplicationHost
@ stub BiTerminateApplicationHost2
@ stub BiTerminateApplicationHostForUser
@ stub BiUpdateBackgroundAccessApplicationsForUser
@ stub BiUpdateLockScreenApplications
@ stdcall -private DllCanUnloadNow()
@ stdcall -private DllGetActivationFactory(ptr ptr)
@ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stub PsmApplyTaskCompletion
@ stub PsmBlockAppStateChangeCompletion
@ stub PsmDisconnect
@ stub PsmGetSessionInfo
@ stub PsmInitializeExtension
@ stub PsmIsProcessInApplication
@ stub PsmIsProcessInApplication2
@ stub PsmQueryApplicationInformation
@ stub PsmQueryApplicationInformation2
@ stub PsmQueryApplicationInterferenceCount
@ stub PsmQueryApplicationInterferenceCount2
@ stub PsmQueryApplicationList
@ stub PsmQueryApplicationList2
@ stub PsmQueryApplicationProperties
@ stub PsmQueryApplicationProperties2
@ stub PsmQueryApplicationProperties3
@ stub PsmQueryApplicationPropertiesByUser
@ stub PsmQueryApplicationResourceUsage
@ stub PsmQueryApplicationResourceUsage2
@ stub PsmQueryApplicationResourceUsageForTimer
@ stub PsmQueryCurrentAppState
@ stub PsmQueryMaxMemoryUsage
@ stub PsmQueryMaxMemoryUsage2
@ stub PsmQueryMemoryUsage
@ stub PsmQueryMemoryUsage2
@ stub PsmQueryMemoryUsageByUser
@ stub PsmQueryProcessList
@ stub PsmQueryProcessList2
@ stub PsmQuerySharedCommitByUser
@ stub PsmQueryTaskCompletionInformation
@ stub PsmQueryTaskCompletionInformation2
@ stub PsmRegisterAppPriorityNotification
@ stub PsmRegisterAppStateChangeNotification
@ stub PsmRegisterApplicationNotification
@ stub PsmRegisterApplicationNotification2
@ stub PsmRegisterDynamicProcess
@ stub PsmRegisterKeyNotification
@ stub PsmRegisterManagerType
@ stub PsmResetMaxMemoryUsage
@ stub PsmResetMaxMemoryUsage2
@ stub PsmResetMaxMemoryUsageByUser
@ stub PsmSetApplicationPriority
@ stub PsmSetApplicationPriority2
@ stub PsmSetApplicationProperties
@ stub PsmSetApplicationProperties2
@ stub PsmSetApplicationProperties3
@ stub PsmSetApplicationPropertiesByUser
@ stub PsmSetApplicationState
@ stub PsmSetApplicationState2
@ stub PsmShutdownApplication
@ stub PsmTimerCleanup
@ stub PsmTimerElapsedResourceTimeGet
@ stub PsmTimerInitialize
@ stub PsmTimerRemainingResourceTimeGet
@ stub PsmTimerStart
@ stub PsmUnblockAppStateChangeCompletion
@ stub PsmUnregisterAppStateChangeNotification
@ stub PsmWaitForAppResume
@ stdcall RegisterAppConstrainedChangeNotification(ptr ptr ptr)
@ stdcall RegisterAppStateChangeNotification(ptr ptr ptr)
@ stdcall UnregisterAppConstrainedChangeNotification(ptr)
@ stdcall UnregisterAppStateChangeNotification(ptr)
