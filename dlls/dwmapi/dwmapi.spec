100 stub DwmpDxGetWindowSharedSurface
101 stub DwmpDxUpdateWindowSharedSurface
102 stdcall DwmEnableComposition(long)
103 stub -noname DwmpRestartComposition
104 stub -noname DwmpSetColorizationColor
105 stub -noname DwmpStartOrStopFlip3D
106 stdcall -noname DwmpIsCompositionCapable(ptr ptr)
107 stdcall -noname DwmpGetGlobalState(ptr)
108 stub -noname DwmpEnableRedirection
109 stub -noname DwmpOpenGraphicsStream
110 stub -noname DwmpCloseGraphicsStream
112 stub -noname DwmpSetGraphicsStreamTransformHint
113 stdcall -noname DwmpActivateLivePreview()
114 stdcall -noname DwmpQueryThumbnailType()
115 stub -noname DwmpStartupViaUserInit
118 stub -noname DwmpGetAssessment
119 stub -noname DwmpGetAssessmentUsage
120 stub -noname DwmpSetAssessmentUsage
121 stub -noname DwmpIsSessionDWM
124 stdcall -noname DwmpRegisterThumbnail()
125 stub DwmpDxBindSwapChain
126 stub DwmpDxUnbindSwapChain
127 stdcall -noname DwmpGetColorizationParameters(ptr)
128 stub DwmpDxgiIsThreadDesktopComposited
129 stub -noname DwmpDxgiDisableRedirection
130 stub -noname DwmpDxgiEnableRedirection
131 stdcall -noname DwmpSetColorizationParameters(ptr long)
132 stub -noname DwmpGetCompositionTimingInfoEx
133 stub DwmpDxUpdateWindowRedirectionBltSurface
134 stub -noname DwmpDxSetContentHostingInformation
135 stub DwmpRenderFlick
136 stub DwmpAllocateSecurityDescriptor
137 stub DwmpFreeSecurityDescriptor
138 stdcall -noname DwmpBeginTransitionRequest()
139 stdcall -noname DwmpTransitionWindow()
140 stdcall -noname DwmpEndTransitionRequest()
141 stdcall -noname DwmpTransitionWindowWithRects()
142 stub @
143 stub DwmpEnableDDASupport
144 stub @
145 stub @
146 stub @
147 stub @
148 stub @
150 stub @
151 stub @
152 stub @
153 stub @
154 stub @
155 stub @
156 stub DwmTetherTextContact
157 stub @
158 stub @
159 stdcall -noname DwmpUpdateAccentBlurRect()
160 stub @
161 stub @
162 stub @
163 stub @
164 stub @

# @ stdcall -private DllCanUnloadNow()
# @ stdcall -private DllGetClassObject(ptr ptr ptr)
@ stdcall DwmAttachMilContent(long)
@ stdcall DwmDefWindowProc(long long long long ptr)
@ stdcall DwmDetachMilContent(long)
@ stdcall DwmEnableBlurBehindWindow(ptr ptr)
@ stdcall DwmEnableMMCSS(long)
@ stdcall DwmExtendFrameIntoClientArea(long ptr)
@ stdcall DwmFlush()
@ stdcall DwmGetColorizationColor(ptr ptr)
@ stdcall DwmGetCompositionTimingInfo(long ptr)
@ stdcall DwmGetGraphicsStreamClient(long ptr)
@ stdcall DwmGetGraphicsStreamTransformHint(long ptr)
@ stdcall DwmGetTransportAttributes(ptr ptr ptr)
@ stdcall DwmGetUnmetTabRequirements(ptr ptr)
@ stdcall DwmGetWindowAttribute(ptr long ptr long)
@ stdcall DwmInvalidateIconicBitmaps(ptr)
@ stdcall DwmIsCompositionEnabled(ptr)
@ stub DwmModifyPreviousDxFrameDuration
@ stdcall DwmQueryThumbnailSourceSize()
@ stdcall DwmRegisterThumbnail(long long ptr)
@ stdcall DwmRenderGesture(long long ptr ptr)
@ stub DwmSetDxFrameDuration
@ stdcall DwmSetIconicLivePreviewBitmap(long long ptr long)
@ stdcall DwmSetIconicThumbnail(long long long)
@ stdcall DwmSetPresentParameters(ptr ptr)
@ stdcall DwmSetWindowAttribute(long long ptr long)
@ stdcall DwmShowContact(long long)
@ stdcall DwmTetherContact(long long int64)
# @ stub DwmTransitionOwnedWindow
@ stdcall DwmUnregisterThumbnail(long)
@ stdcall DwmUpdateThumbnailProperties(ptr ptr)
