set(QT_QML_GENERATE_AOTSTATS OFF)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    CorePrivate
    GuiPrivate
    Concurrent
    Quick
    QuickControls2
    Multimedia
    Sql
    Network
    NetworkAuth
    Protobuf
    Widgets
    WebEngineCore
    WebEngineQuick
    WebSockets
    Xml)

find_package(logfault CONFIG REQUIRED)
#find_package(hunspell REQUIRED)
find_package(cmark REQUIRED)
find_package(KF6SyntaxHighlighting REQUIRED)
find_package(ICU REQUIRED COMPONENTS uc i18n data)
find_package(Pj REQUIRED)
find_package(nlohmann_json_schema_validator REQUIRED)
find_package(sentry REQUIRED)

if(UNIX)
    include(FindPkgConfig)
    find_package(PkgConfig REQUIRED)
    find_package(QCoro6 REQUIRED COMPONENTS Core Network DBus)
    pkg_check_modules(LIBUUID REQUIRED uuid IMPORTED_TARGET)
    pkg_check_modules(LIBUSB1 REQUIRED libusb-1.0 IMPORTED_TARGET)
    pkg_check_modules(LIBHIDAPI REQUIRED hidapi-hidraw IMPORTED_TARGET)
    pkg_check_modules(LIBAV REQUIRED libavcodec libavutil libswscale IMPORTED_TARGET)
    list(APPEND PLATFORM_LIBRARIES
        PkgConfig::LIBUUID
        PkgConfig::LIBUSB1
        PkgConfig::LIBHIDAPI
        PkgConfig::LIBAV)

    if(FLATPAK)
        list(APPEND PLATFORM_LIBRARIES
            sqlcipher
            stemmer)
    else()
        find_package(sqlcipher REQUIRED)
        find_package(SnowballStem REQUIRED)
        list(APPEND PLATFORM_LIBRARIES
            QCoro6::DBus
            sqlcipher::sqlcipher
            SnowballStem::libstemmer)
    endif()
else()
    find_package(SnowballStem REQUIRED)
    find_package(sqlcipher REQUIRED)
    find_package(hidapi REQUIRED)
    find_package(libusb REQUIRED)
    find_package(wintoast REQUIRED)
    find_package(QHotkey REQUIRED)
    find_package(ffmpeg REQUIRED)
    find_package(QCoro6 REQUIRED COMPONENTS Core Network)

    list(APPEND PLATFORM_LIBRARIES
        SnowballStem::libstemmer
        sqlcipher::sqlcipher
        hidapi::hidapi
        libusb::libusb
        wintoast::wintoast
        QHotkey
        runtimeobject
        ffmpeg::avcodec
        ffmpeg::avutil
        ffmpeg::swscale
        cfgmgr32)
endif()

set(APP_SOURCES main.cpp)
set(APP_OUTPUT_NAME gonnect)

if(APPLE)
    set(APP_OUTPUT_NAME GOnnect)
    set(app_icon_macos "${PROJECT_SOURCE_DIR}/resources/artwork/gonnect.icns")
    set_source_files_properties(${app_icon_macos} PROPERTIES
           MACOSX_PACKAGE_LOCATION "Resources")

    list(APPEND PLATFORM_LIBRARIES
        "-framework Security"
        "-framework Network")

elseif(LINUX)
    pkg_check_modules(LIBNOTIFY REQUIRED libnotify IMPORTED_TARGET)
    pkg_check_modules(LIBPULSE REQUIRED libpulse IMPORTED_TARGET)
    pkg_check_modules(LIBPIPEWIRE REQUIRED libpipewire-0.3 IMPORTED_TARGET)
    pkg_check_modules(XCB REQUIRED xcb IMPORTED_TARGET)
    pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client IMPORTED_TARGET)

    list(APPEND PLATFORM_LIBRARIES
        PkgConfig::LIBPULSE
        PkgConfig::LIBPIPEWIRE
        PkgConfig::LIBNOTIFY
        PkgConfig::XCB
        PkgConfig::WAYLAND_CLIENT
        Qt6::DBus)

    set(DBUS_SOURCES)
    qt_add_dbus_adaptor(DBUS_SOURCES ../specs/org.freedesktop.application.xml
        QObject
        ""
        DBusActivationAdapter
        DBusActivationAdapter
    )
    qt_add_dbus_adaptor(DBUS_SOURCES ../specs/de.gonicus.gonnect.api.xml
        QObject
        ""
        GOnnectDBusAPIAdaptor
        GOnnectDBusAPIAdaptor
    )
    qt_add_dbus_adaptor(DBUS_SOURCES ../specs/org.gnome.ShellSearchProvider2.xml
        QObject
        ""
        ShellSearchProvider2Adapter
        ShellSearchProvider2Adapter
    )

    set_source_files_properties(
        ../specs/org.freedesktop.application.xml
        ../specs/org.mpris.MediaPlayer2.Player.xml
        ../specs/org.freedesktop.ScreenSaver.xml
        ../specs/org.freedesktop.portal.Session.xml
        ../specs/org.freedesktop.portal.Request.xml
        ../specs/org.freedesktop.portal.Secret.xml
        NO_NAMESPACE ON
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.application.xml
        DBusActivationInterface
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.mpris.MediaPlayer2.Player.xml
        MediaPlayerInterface
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.ScreenSaver.xml
        ScreenSaverInterface
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.GlobalShortcuts.xml
        GlobalShortcutsInterface
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.Session.xml
        PortalSession
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.Request.xml
        PortalRequest
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.Settings.xml
        PortalSettings
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.NetworkMonitor.xml
        NetworkMonitor
    )
    qt_add_dbus_interface(DBUS_SOURCES ../specs/org.freedesktop.portal.Secret.xml
        PortalSecret
    )

elseif(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS ProtobufPrivate)
    list(APPEND PLATFORM_LIBRARIES Iphlpapi.lib Qt6::ProtobufPrivate)
    list(APPEND APP_SOURCES platform/windows/QtProtobufMsvcLinkFix.cpp gonnect.rc)
endif()

qt_add_resources(APP_SOURCES application.qrc)
qt_add_resources(APP_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/icons.qrc)
qt_add_resources(APP_SOURCES ../migrate/migrationscripts.qrc)
qt_add_resources(APP_SOURCES ${PROJECT_BINARY_DIR}/resources/templates/templates.qrc)

qt_add_executable(gonnect
    ${app_icon_macos}
    ${APP_SOURCES}
    ${DBUS_SOURCES}
)

set_source_files_properties(platform/linux/LinuxPlatformSession.cpp
    PROPERTIES COMPILE_OPTIONS "-Wno-gnu-statement-expression-from-macro-expansion")

set_target_properties(gonnect PROPERTIES
    QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode"
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_ICON_FILE gonnect.icns
    MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/resources/macos/Info.plist"
    OUTPUT_NAME ${APP_OUTPUT_NAME}
)

set(gonnect_qml_singletons
    ui/components/dialogs/DialogFactory.qml
    ui/CertificateProfile.qml
)
set_source_files_properties(${gonnect_qml_singletons} PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

add_subdirectory(contacts/ldap)
add_subdirectory(contacts/csv)
add_subdirectory(calendar/caldav)
add_subdirectory(contacts/carddav)
add_subdirectory(contacts/eds)
add_subdirectory(calendar/eds)
add_subdirectory(contacts/akonadi)
add_subdirectory(calendar/akonadi)
add_subdirectory(contacts/msgraph)
add_subdirectory(calendar/msgraph)

find_package(Qt6Keychain REQUIRED)

set_source_files_properties(ui/scripts/util.js PROPERTIES QT_QML_SOURCE_TYPENAME Util)
set_source_files_properties(ui/scripts/phoneNumberUtil.js PROPERTIES QT_QML_SOURCE_TYPENAME PhoneNumberUtil)

configure_file(MSOAuthManagerConfig.h.in MSOAuthManagerConfig.h)

if(FLATPAK)
    set(PLATFORM_SOURCES
        dbus/portal/AbstractPortal.h
        dbus/portal/AbstractPortal.cpp
        dbus/portal/AccountPortal.h
        dbus/portal/AccountPortal.cpp
        dbus/portal/BackgroundPortal.h
        dbus/portal/BackgroundPortal.cpp
        dbus/portal/CameraPortal.h
        dbus/portal/CameraPortal.cpp
        dbus/portal/GlobalShortcutPortal.h
        dbus/portal/GlobalShortcutPortal.cpp
        dbus/portal/InhibitPortal.h
        dbus/portal/InhibitPortal.cpp
        dbus/portal/SettingsPortal.h
        dbus/portal/SettingsPortal.cpp
        dbus/portal/SecretPortal.h
        dbus/portal/SecretPortal.cpp

        dbus/GOnnectDBusAPI.h
        dbus/GOnnectDBusAPI.cpp
        dbus/KRunnerAdapter.h
        dbus/KRunnerAdapter.cpp

        platform/flatpak/FlatpakUserInfo.h
        platform/flatpak/FlatpakUserInfo.cpp
        platform/linux/LinuxNotificationManager.h
        platform/linux/LinuxNotificationManager.cpp
        platform/linux/MPRISExternalMediaManager.cpp
        platform/linux/MPRISExternalMediaManager.h
        platform/flatpak/FlatpakBackgroundManager.h
        platform/flatpak/FlatpakBackgroundManager.cpp
        platform/flatpak/FlatpakThemeManager.h
        platform/flatpak/FlatpakThemeManager.cpp
        platform/flatpak/FlatpakNetworkHelper.h
        platform/flatpak/FlatpakNetworkHelper.cpp
        platform/flatpak/FlatpakInhibitHelper.h
        platform/flatpak/FlatpakInhibitHelper.cpp
        platform/flatpak/FlatpakGlobalShortcuts.h
        platform/flatpak/FlatpakGlobalShortcuts.cpp
        platform/linux/LinuxDesktopSearchProvider.h
        platform/linux/LinuxDesktopSearchProvider.cpp
        platform/linux/LinuxPlatformSession.h
        platform/linux/LinuxPlatformSession.cpp
        platform/linux/PipeWireCameraSource.h
        platform/linux/PipeWireCameraSource.cpp
        platform/linux/PipeWireFrameConverter.h
        platform/linux/PipeWireFrameConverter.cpp
    )

elseif(LINUX)
    set(PLATFORM_SOURCES
        dbus/GOnnectDBusAPI.h
        dbus/GOnnectDBusAPI.cpp
        dbus/KRunnerAdapter.h
        dbus/KRunnerAdapter.cpp

        platform/linux/LinuxUserInfo.h
        platform/linux/LinuxUserInfo.cpp
        platform/linux/LinuxNotificationManager.h
        platform/linux/LinuxNotificationManager.cpp
        platform/linux/LinuxNetworkHelper.cpp
        platform/linux/LinuxNetworkHelper.h
        platform/linux/MPRISExternalMediaManager.cpp
        platform/linux/MPRISExternalMediaManager.h

        platform/dummy/DummyBackgroundManager.cpp
        platform/dummy/DummyBackgroundManager.h
        platform/dummy/DummyGlobalShortcuts.h
        platform/dummy/DummyGlobalShortcuts.cpp

        platform/dummy/DummyThemeManager.cpp
        platform/dummy/DummyThemeManager.h
        platform/dummy/DummyInhibitHelper.h
        platform/dummy/DummyInhibitHelper.cpp

        platform/linux/LinuxDesktopSearchProvider.h
        platform/linux/LinuxDesktopSearchProvider.cpp
        platform/linux/LinuxPlatformSession.h
        platform/linux/LinuxPlatformSession.cpp
        platform/linux/PipeWireCameraSource.h
        platform/linux/PipeWireCameraSource.cpp
        platform/linux/PipeWireFrameConverter.h
        platform/linux/PipeWireFrameConverter.cpp
    )

elseif(APPLE)
    set(PLATFORM_SOURCES
        platform/dummy/DummyNotificationManager.h
        platform/dummy/DummyNotificationManager.cpp
        platform/dummy/DummyUserInfo.cpp
        platform/dummy/DummyUserInfo.h
        platform/dummy/DummyExternalMediaManager.cpp
        platform/dummy/DummyExternalMediaManager.h
        platform/dummy/DummyBackgroundManager.cpp
        platform/dummy/DummyBackgroundManager.h
        platform/dummy/DummyThemeManager.cpp
        platform/dummy/DummyThemeManager.h
        platform/macos/MacOSNetworkHelper.cpp
        platform/macos/MacOSNetworkHelper.h
        platform/dummy/DummyInhibitHelper.h
        platform/dummy/DummyInhibitHelper.cpp
        platform/dummy/DummyGlobalShortcuts.h
        platform/dummy/DummyGlobalShortcuts.cpp
        platform/dummy/DummySearchProvider.h
        platform/dummy/DummySearchProvider.cpp
        platform/dummy/DummyPlatformSession.h
        platform/dummy/DummyPlatformSession.cpp)
elseif(WIN32)
    set(PLATFORM_SOURCES
        platform/windows/WindowsUserInfo.cpp
        platform/windows/WindowsUserInfo.h
        platform/dummy/DummyBackgroundManager.cpp
        platform/dummy/DummyBackgroundManager.h
        platform/windows/WindowsThemeManager.cpp
        platform/windows/WindowsThemeManager.h
        platform/windows/EventLog.h
        platform/windows/WindowsEventLogHandler.h
        platform/windows/WindowsNetworkHelper.cpp
        platform/windows/WindowsNetworkHelper.h
        platform/windows/WindowsNotificationManager.h
        platform/windows/WindowsNotificationManager.cpp
        platform/windows/WindowsInhibitHelper.h
        platform/windows/SmtcExternalMediaManager.h
        platform/windows/SmtcExternalMediaManager.cpp
        platform/windows/WindowsInhibitHelper.cpp
        platform/windows/WindowsGlobalShortcuts.h
        platform/windows/WindowsGlobalShortcuts.cpp
        platform/dummy/DummySearchProvider.h
        platform/dummy/DummySearchProvider.cpp
        platform/dummy/DummyPlatformSession.h
        platform/dummy/DummyPlatformSession.cpp
    )
else()
    set(PLATFORM_SOURCES
        platform/dummy/DummyNotificationManager.h
        platform/dummy/DummyNotificationManager.cpp
        platform/dummy/DummyUserInfo.cpp
        platform/dummy/DummyUserInfo.h
        platform/dummy/DummyExternalMediaManager.cpp
        platform/dummy/DummyExternalMediaManager.h
        platform/dummy/DummyBackgroundManager.cpp
        platform/dummy/DummyBackgroundManager.h
        platform/dummy/DummyThemeManager.cpp
        platform/dummy/DummyThemeManager.h
        platform/dummy/DummyNetworkHelper.cpp
        platform/dummy/DummyNetworkHelper.h
        platform/dummy/DummyInhibitHelper.h
        platform/dummy/DummyInhibitHelper.cpp
        platform/dummy/DummyGlobalShortcuts.h
        platform/dummy/DummyGlobalShortcuts.cpp
        platform/dummy/DummySearchProvider.h
        platform/dummy/DummySearchProvider.cpp
        platform/dummy/DummyPlatformSession.h
        platform/dummy/DummyPlatformSession.cpp)
endif()

qt_add_qml_module(gonnect
    URI base
    VERSION 1.0
    QML_FILES
        Main.qml

        ${gonnect_qml_singletons}

        ui/components/chat/AddReactionButton.qml
        ui/components/chat/Chat.qml
        ui/components/chat/ChatButtonBar.qml
        ui/components/chat/ChatMessageAttachmentRectangle.qml
        ui/components/chat/ChatMessageBox.qml
        ui/components/chat/ChatMessageList.qml
        ui/components/chat/ChatMessageListItem.qml
        ui/components/chat/ChatMessageListItemContent.qml
        ui/components/chat/ChatMessageListItemRelatedContent.qml
        ui/components/chat/ChatUserPresenceStatusIndicator.qml
        ui/components/chat/ChatRoomContextMenu.qml
        ui/components/chat/ChatRoomList.qml
        ui/components/chat/ChatRoomListItem.qml
        ui/components/chat/ChatRoomListSectionHeader.qml
        ui/components/chat/ChatRoomListThreadItem.qml
        ui/components/chat/ChatUnjoinedPage.qml
        ui/components/chat/CodeBlock.qml
        ui/components/chat/DeviceVerification.qml
        ui/components/chat/FileAttachment.qml
        ui/components/chat/MultiText.qml
        ui/components/chat/PinnedChatMessagesList.qml
        ui/components/chat/ReactionButton.qml
        ui/components/chat/ReadMarker.qml

        ui/components/conference/ConferencePhase.qml
        ui/components/conference/LabeledDeviceSelector.qml
        ui/components/conference/Prejoin.qml

        ui/components/controls/AudioFileSelector.qml
        ui/components/controls/AudioLevelButton.qml
        ui/components/controls/AudioPlayer.qml
        ui/components/controls/BarButton.qml
        ui/components/controls/BottomButtonBar.qml
        ui/components/controls/BottomButtonBarButton.qml
        ui/components/controls/BusyIndicator.qml
        ui/components/controls/Button.qml
        ui/components/controls/ButtonBarSeparator.qml
        ui/components/controls/CameraSelector.qml
        ui/components/controls/CheckBox.qml
        ui/components/controls/ClipboardButton.qml
        ui/components/controls/ComboBox.qml
        ui/components/controls/ControlBar.qml
        ui/components/controls/DtmfDialer.qml
        ui/components/controls/EmojiButton.qml
        ui/components/controls/EmojiPicker.qml
        ui/components/controls/FavIcon.qml
        ui/components/controls/FavoriteListItemBig.qml
        ui/components/controls/FileDropArea.qml
        ui/components/controls/HeaderIconButton.qml
        ui/components/controls/HideableMenuItem.qml
        ui/components/controls/HideableMenuSeparator.qml
        ui/components/controls/JoinRuleComboBox.qml
        ui/components/controls/Label.qml
        ui/components/controls/LabeledItem.qml
        ui/components/controls/ListItemButton.qml
        ui/components/controls/MenuContactInfo.qml
        ui/components/controls/MicrophoneSelector.qml
        ui/components/controls/SearchField.qml
        ui/components/controls/Switch.qml
        ui/components/controls/TabBar.qml
        ui/components/controls/TabButton.qml
        ui/components/controls/TextEdit.qml
        ui/components/controls/TextField.qml
        ui/components/controls/VideoPlayer.qml
        ui/components/controls/VoiceMailField.qml
        ui/components/controls/VolumeSlider.qml

        ui/components/crash/CrashMessages.qml
        ui/components/crash/CrashReportWindow.qml
        ui/components/crash/CrashSystemInformation.qml
        ui/components/crash/CrashTechnicalData.qml

        ui/components/dialogs/CredentialsDialog.qml
        ui/components/dialogs/BaseDialog.qml
        ui/components/dialogs/ConfirmDialog.qml
        ui/components/dialogs/ConfirmDialogWithText.qml
        ui/components/dialogs/InfoDialog.qml
        ui/components/dialogs/OauthLoginDialog.qml
        # Dynamic UI
        ui/components/BaseWidget.qml
        ui/components/ActivitiesWidget.qml
        ui/components/DateEventsWidget.qml
        ui/components/FavoritesWidget.qml
        ui/components/HistoryWidget.qml
        ui/components/WebViewWidget.qml
        ui/components/ChatWidget.qml
        ui/components/AdditionalSettings.qml

        ui/components/pages/Call.qml
        ui/components/pages/Chats.qml
        ui/components/pages/Conference.qml
        ui/components/pages/Emergency.qml
        # Dynamic UI
        ui/components/pages/BasePage.qml

        ui/components/popups/AudioDeviceMenu.qml
        ui/components/popups/BurgerMenu.qml
        ui/components/popups/CallMoreMenu.qml
        ui/components/popups/CameraPreviewSelector.qml
        ui/components/popups/ChatUserSearch.qml
        ui/components/popups/ConferenceMoreMenu.qml
        ui/components/popups/ConferenceViewMenu.qml
        ui/components/popups/CreateChatRoom.qml
        ui/components/popups/DesktopMediaSelection.qml
        ui/components/popups/DialInInfo.qml
        ui/components/popups/EditChatRoom.qml
        ui/components/popups/EditChatMessage.qml
        ui/components/popups/EditStatusText.qml
        ui/components/popups/EditUrlDialog.qml
        ui/components/popups/EmojiPickerPopup.qml
        ui/components/popups/FileSelectionOverview.qml
        ui/components/popups/FilteredEmojis.qml
        ui/components/popups/HistoryListContextMenu.qml
        ui/components/popups/ImageSendPreview.qml
        ui/components/popups/InviteChatRoom.qml
        ui/components/popups/InvitedToChatRoom.qml
        ui/components/popups/JitsiHistoryListContextMenu.qml
        ui/components/popups/KnockChatRoom.qml
        ui/components/popups/KnockedParticipant.qml
        ui/components/popups/LargeImage.qml
        ui/components/popups/LargeVideo.qml
        ui/components/popups/Menu.qml
        ui/components/popups/OwnAvatarContextMenu.qml
        ui/components/popups/PublicRoomSearch.qml
        ui/components/popups/Popup.qml
        ui/components/popups/PopupBackgroundOverlay.qml
        ui/components/popups/SearchResultPopup.qml
        ui/components/popups/TextEditContextMenu.qml
        ui/components/popups/UrlCopyDialog.qml
        ui/components/popups/UserSelect.qml
        ui/components/popups/VideoDeviceMenu.qml
        ui/components/popups/StreamingLightPopup.qml

        ui/components/search/IdentitySelector.qml
        ui/components/search/KeyNavigator.qml
        ui/components/search/SearchCategoryItem.qml
        ui/components/search/SearchCategoryList.qml
        ui/components/search/SearchResultCategory.qml
        ui/components/search/SearchResultItem.qml
        ui/components/search/SearchResultNumberItem.qml

        ui/components/templatefields/TemplateFieldText.qml
        ui/components/templatefields/TemplateFieldFile.qml

        ui/components/AdditionalInfo.qml
        ui/components/AvatarImage.qml
        ui/components/Badge.qml
        ui/components/BottomStatusBar.qml
        ui/components/BuddyStatusIndicator.qml
        ui/components/CallButtonBar.qml
        ui/components/CallDetails.qml
        ui/components/CallerBigAvatar.qml
        ui/components/CallItem.qml
        ui/components/CallList.qml
        ui/components/CallSideBar.qml
        ui/components/CameraErrorLabel.qml
        ui/components/Card.qml
        ui/components/CardHeading.qml
        ui/components/CardHeadingMoreMenuButton.qml
        ui/components/CardList.qml
        ui/components/CardShadow.qml
        ui/components/ChatSideBar.qml
        ui/components/ConferenceButtonBar.qml
        ui/components/ConferenceVideoTile.qml
        ui/components/ConferenceVideoView.qml
        ui/components/CustomWindowHeader.qml
        ui/components/ActivitiesList.qml
        ui/components/DateEventsList.qml
        ui/components/FavoritesList.qml
        ui/components/HistoryList.qml
        ui/components/IndicatorIcon.qml
        ui/components/MainTabBar.qml
        ui/components/PresenceStatusIndicator.qml
        ui/components/RaisedHandsList.qml
        ui/components/RoundedVideoOutput.qml
        ui/components/RoomAvatar.qml
        ui/components/RTTDisplay.qml
        ui/components/SettingsPage.qml
        ui/components/SmallLevelMeter.qml
        ui/components/TogglerList.qml
        ui/components/UsersList.qml
        ui/components/VerifiedIcon.qml
        ui/components/VerticalLevelMeter.qml
        ui/components/WindowHeader.qml
        # Dynamic UI
        ui/components/EditModeOptions.qml

        ui/scripts/phoneNumberUtil.js
        ui/scripts/util.js

        ui/AboutWindow.qml
        ui/AudioEnvWindow.qml
        ui/BaseWindow.qml
        ui/GonnectWindow.qml
        ui/EmergencyCallIncomingWindow.qml
        ui/PreferredIdentityEditWindow.qml
        ui/ShortcutsWindow.qml
        ui/SipTemplateWizard.qml
        # Dynamic UI
        ui/CommonPages.qml
        ui/CommonWidgets.qml
        ui/PageModel.qml
        ui/PageReader.qml
        ui/PageCreationWindow.qml
        ui/PageWriter.qml
        ui/WidgetModel.qml
        ui/WidgetSelectionWindow.qml


    DEPENDENCIES
        QtQml.Models

    SOURCES
        Application.cpp
        Application.h
        AppSettings.h
        AuthManager.cpp
        AuthManager.h
        ConfigValidator.h
        ConfigValidator.cpp
        ErrorBus.h
        ErrorBus.cpp
        GlobalCallState.h
        GlobalCallState.cpp
        GlobalInfo.h
        GlobalInfo.cpp
        GlobalMuteState.h
        GlobalMuteState.cpp
        ICallState.h
        ICallState.cpp
        ReadOnlyConfdSettings.cpp
        ReadOnlyConfdSettings.h
        KeychainSettings.cpp
        KeychainSettings.h
        MainPageSelection.h
        PluginManager.h
        PluginManager.cpp
        SecretResponse.h
        SelectionState.h
        SelectionState.cpp
        StateManager.cpp
        StateManager.h
        Ticker.h
        Ticker.cpp
        UISettings.cpp
        UISettings.h
        MSOAuthManager.cpp
        MSOAuthManager.h
        WaiterHelper.h

        sentry/CrashReportContextModel.h
        sentry/CrashReportContextModel.cpp
        sentry/CrashReportBreadcrumbsModel.cpp
        sentry/CrashReportBreadcrumbsModel.h
        sentry/SentryController.h
        sentry/SentryController.cpp
        sentry/SentryEnvelope.h
        sentry/SentryEnvelope.cpp

        sip/CallHistory.h
        sip/CallHistory.cpp
        sip/CallHistoryItem.h
        sip/CallHistoryItem.cpp
        sip/DtmfGenerator.h
        sip/DtmfGenerator.cpp
        sip/IMHandler.h
        sip/IMHandler.cpp
        sip/NumberStat.h
        sip/NumberStats.h
        sip/NumberStats.cpp
        sip/PhoneNumberCallCount.h
        sip/SIPAccount.h
        sip/SIPAccount.cpp
        sip/SIPAccountManager.h
        sip/SIPAccountManager.cpp
        sip/SIPAudioDevice.h
        sip/SIPAudioDevice.cpp
        sip/SIPBuddy.h
        sip/SIPBuddy.cpp
        sip/SIPCallInfo.h
        sip/SIPCallInfo.cpp
        sip/SIPCallRoutingHop.h
        sip/SIPCallRoutingHop.cpp
        sip/SIPRemotePartyId.h
        sip/SIPRemotePartyId.cpp
        sip/SIPCall.h
        sip/SIPCall.cpp
        sip/SIPCallManager.h
        sip/SIPCallManager.cpp
        sip/SIPEventLoop.h
        sip/SIPEventLoop.cpp
        sip/SIPManager.h
        sip/SIPManager.cpp
        sip/SIPMediaConfig.h
        sip/SIPMediaConfig.cpp
        sip/SIPTemplate.h
        sip/SIPTemplate.cpp
        sip/SIPTemplateField.h
        sip/SIPTemplateField.cpp
        sip/SIPTemplates.h
        sip/SIPTemplates.cpp
        sip/SIPTemplateController.h
        sip/SIPTemplateController.cpp
        sip/SIPUserAgentConfig.h
        sip/SIPUserAgentConfig.cpp
        sip/Pinger.h
        sip/Pinger.cpp
        sip/PreferredIdentity.h
        sip/PreferredIdentity.cpp
        sip/PreferredIdentityValidator.h
        sip/PreferredIdentityValidator.cpp
        sip/Ringer.h
        sip/Ringer.cpp
        sip/RingTone.h
        sip/RingTone.cpp
        sip/RingToneFactory.h
        sip/RingToneFactory.cpp
        sip/Toggler.h
        sip/Toggler.cpp
        sip/TogglerManager.h
        sip/TogglerManager.cpp

        calendar/DateEvent.h
        calendar/DateEvent.cpp
        calendar/DateEventFeederManager.h
        calendar/DateEventFeederManager.cpp
        calendar/DateEventManager.h
        calendar/DateEventManager.cpp
        calendar/IDateEventFeeder.h
        calendar/IDateEventFeederFactory.h

        chat/AllChatProvidersRoomProxyModel.h
        chat/AllChatProvidersRoomProxyModel.cpp
        chat/AllChatProvidersRoomSearchProxyModel.h
        chat/AllChatProvidersRoomSearchProxyModel.cpp
        chat/IChatProvider.h
        chat/IChatProvider.cpp
        chat/IChatRoom.h
        chat/IChatRoom.cpp
        chat/IpcChatRoom.h
        chat/IpcChatRoom.cpp
        chat/IpcConfig.h
        chat/IpcDispatcher.h
        chat/IpcDispatcher.cpp
        chat/IpcInterface.h
        chat/IpcInterface.cpp
        chat/ChatConnectorManager.h
        chat/ChatConnectorManager.cpp
        chat/ChatMessage.h
        chat/ChatMessage.cpp
        chat/ChatMessageContainer.h
        chat/ChatMessageContainer.cpp
        chat/ChatMessageContentAudioFile.h
        chat/ChatMessageContentImage.h
        chat/ChatMessageContentImage.cpp
        chat/ChatMessageContentFile.h
        chat/ChatMessageContentFile.cpp
        chat/ChatMessageContentText.h
        chat/ChatMessageContentText.cpp
        chat/ChatMessageContentUserStateChange.h
        chat/ChatMessageContentUserStateChange.cpp
        chat/ChatMessageContentVideoFile.h
        chat/ChatMessageContentVideoFile.cpp
        chat/ChatMessageContentPart.h
        chat/ChatMessageContentPart.cpp
        chat/ChatMessageContentRemoved.h
        chat/ChatMessageContentRemoved.cpp
        chat/ChatMessageReaction.h
        chat/ChatMessageReaction.cpp
        # FTS5
        chat/ChatMessageSearchIndexer.h
        chat/ChatMessageSearchIndexer.cpp
        chat/ChatMessageSearchModel.h
        chat/ChatMessageSearchModel.cpp
        chat/ChatMessageSearchPreprocessor.h
        chat/ChatMessageSearchPreprocessor.cpp
        chat/ChatMessageSearchProvider.h
        chat/ChatMessageSearchProvider.cpp
        chat/ChatModel.h
        chat/ChatModel.cpp
        chat/ChatThreadModel.h
        chat/ChatThreadModel.cpp
        chat/ChatUser.h
        chat/ChatUser.cpp
        chat/ChatUsersModel.h
        chat/ChatUsersModel.cpp
        chat/ChatUsersProxyModel.h
        chat/ChatUsersProxyModel.cpp
        chat/ChatProxyModel.h
        chat/ChatProxyModel.cpp
        chat/ChatRoomModel.h
        chat/ChatRoomModel.cpp
        chat/ChatRoomProxyModel.h
        chat/ChatRoomProxyModel.cpp
        chat/ChatRoomSearchModel.h
        chat/ChatRoomSearchModel.cpp
        chat/ChatRoomUsers.h
        chat/ChatRoomUsers.cpp
        chat/ChatRoomUsersProxyModel.h
        chat/ChatRoomUsersProxyModel.cpp
        chat/ChatUserSearchModel.h
        chat/ChatUserSearchModel.cpp
        chat/ConferenceChatRoom.h
        chat/ConferenceChatRoom.cpp
        chat/CrossSigningSecret.h
        chat/CrossSigningSymbol.h
        chat/MessageJumpInfo.h
        chat/NotificationSetting.h
        chat/PinnedChatMessages.h
        chat/PinnedChatMessages.cpp
        chat/PublicChatRoom.h

        conference/ConferenceLinkedRoomsProxyModel.h
        conference/ConferenceLinkedRoomsProxyModel.cpp
        conference/ConferenceStage.h
        conference/ConferenceStage.cpp
        conference/ConferenceTileModel.h
        conference/ConferenceTileModel.cpp
        conference/ConferenceTileProxyModel.h
        conference/ConferenceTileProxyModel.cpp
        conference/ConferenceUser.h
        conference/ConferenceUser.cpp
        conference/ConferenceVideoModel.h
        conference/ConferenceVideoModel.cpp
        conference/ConferenceVideoOutput.h
        conference/ConferenceVideoOutput.cpp
        conference/ConferenceVideoSource.h
        conference/ConferenceVideoSource.cpp
        conference/IConferenceConnector.h
        conference/JitsiSessionProtocol.h
        conference/JitsiSessionProtocol.cpp
        conference/JitsiVideoProtocol.h
        conference/JitsiVideoProtocol.cpp
        conference/JitsiVideoBridge.h
        conference/JitsiVideoBridge.cpp
        conference/JitsiVideoServer.h
        conference/JitsiVideoServer.cpp

        contacts/AddressBook.cpp
        contacts/AddressBook.h
        contacts/AddressBookManager.cpp
        contacts/AddressBookManager.h
        contacts/AvatarManager.cpp
        contacts/AvatarManager.h
        contacts/BlockInfo.cpp
        contacts/BlockInfo.h
        contacts/Contact.cpp
        contacts/Contact.h
        contacts/ContactSerializer.cpp
        contacts/ContactSerializer.h
        contacts/EmergencyContact.h
        contacts/EmergencyContact.cpp
        contacts/EmergencyContactsModel.h
        contacts/EmergencyContactsModel.cpp
        contacts/FuzzyCompare.cpp
        contacts/FuzzyCompare.h
        contacts/IAddressBookFeeder.h
        contacts/PhoneCodeLookup.h
        contacts/PhoneCodeLookup.cpp
        contacts/PhoneNumberUtil.cpp
        contacts/PhoneNumberUtil.h
        contacts/ResponseLoader.h
        contacts/ResponseLoader.cpp
        contacts/ResponseItem.h
        contacts/ResponseItem.cpp
        contacts/ResponseTreeItem.h
        contacts/ResponseTreeItem.cpp
        contacts/ResponseTreeModel.h
        contacts/ResponseTreeModel.cpp
        contacts/IAddressBookFactory.h

        helper/AggregatedDirectRoomsOfContact.h
        helper/AggregatedDirectRoomsOfContact.cpp
        helper/AudioHelper.h
        helper/AudioHelper.cpp
        helper/AvatarPrioHelper.h
        helper/AvatarPrioHelper.cpp
        helper/CertHelper.h
        helper/CertHelper.cpp
        helper/ChatMessageTransformer.h
        helper/ChatMessageTransformer.cpp
        helper/CodeHighlighter.h
        helper/CodeHighlighter.cpp
        helper/ConferenceFavoriteHelper.h
        helper/ConferenceFavoriteHelper.cpp
        helper/ContactHelper.h
        helper/ContactHelper.cpp
        helper/FileContentHelper.h
        helper/FileContentHelper.cpp
        helper/GenericFavoriteHelper.h
        helper/GenericFavoriteHelper.cpp
        helper/OriginHelper.h
        helper/OriginHelper.cpp
        helper/SecretGenerator.h
        helper/SecretGenerator.cpp
        helper/SipFavoriteHelper.h
        helper/SipFavoriteHelper.cpp
        # helper/SpellCheckHighlighter.h
        # helper/SpellCheckHighlighter.cpp
        helper/TextFormatHelper.h
        helper/TextFormatHelper.cpp
        helper/VideoCallHelper.h
        helper/VideoCallHelper.cpp

        media/AudioLevel.h
        media/AudioLevel.cpp
        media/AudioLevelMeter.h
        media/AudioLevelMeter.cpp
        media/AudioManager.h
        media/AudioManager.cpp
        media/AudioPort.h
        media/AudioPort.cpp
        media/AudioProcessor.h
        media/AudioProcessor.cpp
        media/CameraPreview.h
        media/CameraPreview.cpp
        media/CameraSource.h
        media/CameraSource.cpp
        media/EncodedFrame.h
        media/FramePump.h
        media/FramePump.cpp
        media/KeyFrameGate.h
        media/KeyFrameGate.cpp
        media/LibAvLogging.h
        media/LibAvLogging.cpp
        media/LibAvPointers.h
        media/PlanarVideoBuffer.h
        media/PlanarVideoBuffer.cpp
        media/QtCameraSource.h
        media/QtCameraSource.cpp
        media/Sniffer.h
        media/Sniffer.cpp
        media/TrackDecoder.h
        media/TrackDecoder.cpp
        media/VideoCodec.h
        media/VideoDecoder.h
        media/VideoDecoder.cpp
        media/VideoDevice.h
        media/VideoManager.h
        media/VideoManager.cpp

        platform/Credentials.h
        platform/Credentials.cpp
        platform/UserInfo.h
        platform/Notification.h
        platform/Notification.cpp
        platform/NotificationIcon.h
        platform/NotificationIcon.cpp
        platform/NotificationManager.h
        platform/ExternalMediaManager.h
        platform/BackgroundManager.h
        platform/ThemeManager.h
        platform/ThemeManager.cpp
        platform/NetworkHelper.cpp
        platform/NetworkHelper.h
        platform/InhibitHelper.h
        platform/GlobalShortcuts.h
        platform/SearchProvider.h
        platform/PlatformSession.h
        ${PLATFORM_SOURCES}

        presence/ChatUserPresenceStateProvider.h
        presence/ChatUserPresenceStateProvider.cpp
        presence/GlobalStateAggregator.h
        presence/GlobalStateAggregator.cpp
        presence/IPresenceStateProvider.h
        presence/IPresenceStateProvider.cpp
        presence/PresenceState.h
        presence/PresenceStateAggregator.h
        presence/PresenceStateAggregator.cpp
        presence/PresenceStateObjectManager.h
        presence/PresenceStateObjectManager.cpp
        presence/PresenceStateProxy.h
        presence/PresenceStateProxy.cpp
        presence/SIPBuddyPresenceStateProvider.h
        presence/SIPBuddyPresenceStateProvider.cpp

        rtt/RTTProvider.h
        rtt/RTTProvider.cpp
        rtt/RTTMessage.h
        rtt/RTTMessage.cpp
        rtt/RTTModel.h
        rtt/RTTModel.cpp

        ui/ActivitiesModel.h
        ui/ActivitiesModel.cpp
        ui/ActivitiesProxyModel.h
        ui/ActivitiesProxyModel.cpp
        ui/CallsModel.h
        ui/CallsModel.cpp
        ui/CallRoutingHelper.h
        ui/CallRoutingHelper.cpp
        ui/CallRoutingHopInfo.h
        ui/CameraFrameSerializer.h
        ui/CameraFrameSerializer.cpp
        ui/CameraFrameSchemeHandler.h
        ui/CameraFrameSchemeHandler.cpp
        ui/ClipboardHelper.h
        ui/ClipboardHelper.cpp
        ui/DateEventsModel.h
        ui/DateEventsModel.cpp
        ui/EmojiInfo.h
        ui/EmojiInfo.cpp
        ui/EmojiGroupsModel.h
        ui/EmojiGroupsModel.cpp
        ui/EmojiModel.h
        ui/EmojiModel.cpp
        ui/EmojiResolver.h
        ui/EmojiResolver.cpp
        ui/EmojiProxyModel.h
        ui/EmojiProxyModel.cpp
        ui/CallsProxyModel.h
        ui/CallsProxyModel.cpp
        ui/ContactSourceInfoModel.h
        ui/ContactSourceInfoModel.cpp
        ui/EnumTranslation.h
        ui/EnumTranslation.cpp
        ui/FavoritesModel.h
        ui/FavoritesModel.cpp
        ui/FavoritesProxyModel.h
        ui/FavoritesProxyModel.cpp
        ui/FileHelper.h
        ui/FileHelper.cpp
        ui/HistoryContactSearchModel.h
        ui/HistoryContactSearchModel.cpp
        ui/HistoryContactSearchProxyModel.h
        ui/HistoryContactSearchProxyModel.cpp
        ui/HistoryModel.h
        ui/HistoryModel.cpp
        ui/HistoryProxyModel.h
        ui/HistoryProxyModel.cpp
        ui/Icons.h
        ui/Icons.cpp
        ui/JitsiConnector.h
        ui/JitsiConnector.cpp
        ui/JitsiMediaDevice.h
        ui/JitsiMediaDevice.cpp
        ui/JitsiSession.h
        ui/JitsiSession.cpp
        ui/MostCalledModel.h
        ui/MostCalledModel.cpp
        ui/NumberStatsModel.h
        ui/NumberStatsModel.cpp
        ui/NumberStatsProxyModel.h
        ui/NumberStatsProxyModel.cpp
        ui/RaisedHandsProxyModel.h
        ui/RaisedHandsProxyModel.cpp
        ui/RandomRoomNameGenerator.h
        ui/RandomRoomNameGenerator.cpp
        ui/UsersModel.h
        ui/UsersModel.cpp
        ui/PersonCoinProvider.h
        ui/PersonCoinProvider.cpp
        ui/PhoneNumbersModel.h
        ui/PhoneNumbersModel.cpp
        ui/SearchListModel.h
        ui/SearchListModel.cpp
        ui/SearchListProxyModel.h
        ui/SearchListProxyModel.cpp
        ui/SimpleSortProxyModel.h
        ui/SimpleSortProxyModel.cpp
        ui/SIPTemplateModel.h
        ui/SIPTemplateModel.cpp
        ui/SIPTemplatesModel.h
        ui/SIPTemplatesModel.cpp
        ui/SystemTrayMenu.h
        ui/SystemTrayMenu.cpp
        ui/Theme.h
        ui/Theme.cpp
        ui/TogglerModel.h
        ui/TogglerModel.cpp
        ui/TogglerProxyModel.h
        ui/TogglerProxyModel.cpp
        ui/ViewHelper.h
        ui/ViewHelper.cpp
        ui/WebEngineKeyEventFilter.h
        ui/WebEngineKeyEventFilter.cpp
        ui/WindowPixelRatio.h
        ui/WindowPixelRatio.cpp
        ui/WindowShadowMargins.h
        ui/WindowShadowMargins.cpp

        usb/IHeadsetDevice.h
        usb/HeadsetDevice.cpp
        usb/HeadsetDevice.h
        usb/HeadsetDeviceProxy.cpp
        usb/HeadsetDeviceProxy.h
        usb/USBDevices.cpp
        usb/USBDevices.h
        usb/ReportDescriptorEnums.h
        usb/ReportDescriptorEnums.cpp
        usb/ReportDescriptorParser.h
        usb/ReportDescriptorParser.cpp
        usb/ReportDescriptorStructs.h
        usb/ReportDescriptorStructs.cpp

        usb/busylight/IBusylightDevice.h
        usb/busylight/IBusylightDevice.cpp
        usb/busylight/BusylightDeviceManager.h
        usb/busylight/BusylightDeviceManager.cpp
        usb/busylight/KuandoOmega.h
        usb/busylight/KuandoOmega.cpp
        usb/busylight/LuxaforFlag.h
        usb/busylight/LuxaforFlag.cpp
        usb/busylight/LitraBeamLX.h
        usb/busylight/LitraBeamLX.cpp
        usb/busylight/LitraGlow.h
        usb/busylight/LitraGlow.cpp
        usb/busylight/BlinkStick.h
        usb/busylight/BlinkStick.cpp

        webdav/WebDavClient.h
        webdav/WebDavClient.cpp
        webdav/WebDavItem.h
        webdav/WebDavItem.cpp
        webdav/WebDavMultiStatus.h
        webdav/WebDavPropertyRequest.h
        webdav/WebDavPropertyValue.h
        webdav/WebDavPropfindParser.h
        webdav/WebDavPropfindParser.cpp
        webdav/WebDavSyncChanges.h
        webdav/WebDavSyncResult.h
)

# Prevent false GCC errors with QCoro
set_source_files_properties(
    webdav/WebDavClient.cpp
    dbus/portal/CameraPortal.cpp
    media/VideoManager.cpp
    AuthManager.cpp 
    PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-Wno-subobject-linkage>")

qt_add_protobuf(gonnect
    PROTO_FILES
        ../external/protos/chat.proto
)

if(LINUX)
    set_target_properties(gonnect PROPERTIES LINK_FLAGS_RELEASE -s)
    target_link_options(gonnect PRIVATE
        "-Wl,--exclude-libs,libcrypto.a"
        "-Wl,--exclude-libs,libssl.a"
        "-Wl,--exclude-libs,libldap.a"
        "-Wl,--exclude-libs,liblber.a"
        "-Wl,--exclude-libs,libavcodec.a"
        "-Wl,--exclude-libs,libavutil.a"
        "-Wl,--exclude-libs,libswscale.a"
        "-Wl,--exclude-libs,libdav1d.a"
    )
endif()

qt_extract_metatypes(gonnect)
qt_add_translations(gonnect
    TS_FILE_BASE gonnect
    TS_FILE_DIR ${PROJECT_SOURCE_DIR}/i18n
    LUPDATE_OPTIONS -no-obsolete)

if(ENABLE_PCH)
    target_precompile_headers(gonnect PRIVATE pch.h)
endif()

target_link_libraries(gonnect
    PRIVATE
        Qt6::Core
        Qt6::CorePrivate
        Qt6::Concurrent
        Qt6::Gui
        Qt6::Widgets
        Qt6::GuiPrivate
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Multimedia
        Qt6::Sql
        Qt6::Network
        Qt6::NetworkAuth
        Qt6::Protobuf
        Qt6::WebEngineCore
        Qt6::WebEngineQuick
        Qt6::WebSockets
        GOnnectVersion
        ${PLATFORM_LIBRARIES}
        Pj::pjsua2
        qt6keychain
        hid-rp
        #hunspell::hunspell
        cmark::cmark
        KF6::SyntaxHighlighting
        ICU::uc
        ICU::i18n
        ICU::data
        QCoro6::Core
        QCoro6::Network
        nlohmann_json_schema_validator::validator
        sentry::sentry
        ${AKONADI_CONTACT_FACTORY}
        ${AKONADI_CALENDAR_FACTORY}
        ${CARDDAV_CONTACT_FACTORY}
        ${CSV_ADDRESSBOOK_FACTORY}
        ${CALDAV_CALENDAR_FACTORY}
        ${EDS_ADDRESSBOOK_LIBRARIES}
        ${EDS_CALENDAR_LIBRARIES}
        ${LDAP_ADDRESSBOOK_FACTORY}
        ${MSGRAPH_ADDRESSBOOK_FACTORY}
        ${MSGRAPH_CALENDAR_FACTORY}
)

qt_import_plugins(gonnect INCLUDE
     ${AKONADI_CONTACT_FACTORY}
     ${AKONADI_CALENDAR_FACTORY}
     ${CARDDAV_CONTACT_FACTORY}
     ${CSV_ADDRESSBOOK_FACTORY}
     ${CALDAV_CALENDAR_FACTORY}
     ${MSGRAPH_ADDRESSBOOK_FACTORY}
     ${MSGRAPH_CALENDAR_FACTORY}
     ${EDS_ADDRESSBOOK_FACTORY}
     ${EDS_CALENDAR_FACTORY}
     ${LDAP_ADDRESSBOOK_FACTORY})

target_include_directories(gonnect
    PRIVATE
    chat
    dbus
    dbus/portal
    helper
    sentry
    sip
    calendar
    contacts
    conference
    presence
    ui
    ui/chat
    usb
    usb/busylight
    media
    platform
    rtt
    webdav
    ${logfault_INCLUDE_DIRS}
    ${CMAKE_CURRENT_BINARY_DIR}
)

target_compile_definitions(gonnect
   PRIVATE
    SQLITE_HAS_CODEC
    QT_DISABLE_DEPRECATED_BEFORE=0x060B00
    QT_NO_KEYWORDS)

# Add hid-rp header only stuff as "isystem" so that we have a chance
# to ignore the warnings their code issues.
target_include_directories(gonnect
    SYSTEM PRIVATE ../external/hid-rp/hid-rp
)

install(TARGETS gonnect
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})

if(APPLE OR WIN32)
    set(DEPLOY_OPTIONS "")
    if(APPLE)
        set(DEPLOY_OPTIONS "-codesign=-")
    endif()

    qt_generate_deploy_qml_app_script(
        TARGET gonnect
        OUTPUT_SCRIPT deploy_script
        DEPLOY_TOOL_OPTIONS ${DEPLOY_OPTIONS}
        MACOS_BUNDLE_POST_BUILD
        NO_UNSUPPORTED_PLATFORM_ERROR
        DEPLOY_USER_QML_MODULES_ON_UNSUPPORTED_PLATFORM
    )
    install(SCRIPT ${deploy_script})
endif()
