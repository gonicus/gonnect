// Run conference with lib-jitsi-meet
// See src/conference/JitsiSessionProtocol.h

(() => {
    'use strict'
    
    // Also show errors in async functions
    window.addEventListener('unhandledrejection', event => {
        console.error('GOnnect session unhandled error:', event.reason?.stack ?? event.reason)
    })

    const settings = __GONNECT_SESSION_CONFIG__
    const roomName = settings.roomName.toLowerCase()
    const control = createControl()

    const cameraDeviceId = 'gonnect-camera'  // As in gonnectCamera.js
    const transcriberId = 'transcriber'
    const transcriberDialNumber = 'jitsi_meet_transcribe'
    const recordingMetadataKey = 'recording'  // RECORDING_METADATA_ID in jitsi-meet

    // Check symbols of lib-jitsi-meet
    const requiredLibraryApi = [
        'init',
        'setLogLevel',
        'logLevels.WARN',
        'createLocalTracks',
        'mediaDevices.enumerateDevices',
        'mediaDevices.setAudioOutputDevice',
        'mediaDevices.addEventListener',
        'events.mediaDevices.DEVICE_LIST_CHANGED',
        'errors.conference.PASSWORD_REQUIRED',
        'errors.conference.MEMBERS_ONLY_ERROR',
        ...['addEventListener', 'connect', 'disconnect', 'initJitsiConference']
            .map(name => `JitsiConnection.prototype.${name}`),
        ...['CONNECTION_ESTABLISHED', 'CONNECTION_FAILED', 'CONNECTION_DISCONNECTED']
            .map(name => `events.connection.${name}`),
        ...['CONFERENCE_JOINED', 'CONFERENCE_FAILED', 'KICKED', 'CONNECTION_INTERRUPTED',
            'CONNECTION_RESTORED', 'USER_JOINED', 'USER_LEFT', 'USER_ROLE_CHANGED',
            'DISPLAY_NAME_CHANGED', 'PARTICIPANT_PROPERTY_CHANGED', 'PARTICIPANT_SOURCE_UPDATED',
            'DOMINANT_SPEAKER_CHANGED', 'ENDPOINT_MESSAGE_RECEIVED',
            'NON_PARTICIPANT_MESSAGE_RECEIVED', 'MESSAGE_RECEIVED', 'PRIVATE_MESSAGE_RECEIVED',
            'TRANSCRIPTION_STATUS_CHANGED', 'METADATA_UPDATED', 'LOCK_STATE_CHANGED',
            'MEMBERS_ONLY_CHANGED', 'LOBBY_USER_JOINED', 'LOBBY_USER_LEFT', 'TRACK_ADDED',
            'TRACK_REMOVED', 'TRACK_MUTE_CHANGED']
            .map(name => `events.conference.${name}`),
        ...['TRACK_MUTE_CHANGED', 'TRACK_VIDEOTYPE_CHANGED', 'TRACK_OWNER_SET',
            'LOCAL_TRACK_STOPPED']
            .map(name => `events.track.${name}`)
    ]
    const requiredConferenceMethods = [
        'on', 'join', 'leave', 'end', 'myUserId', 'getRole', 'isModerator', 'getParticipants',
        'getParticipantById', 'setDisplayName', 'setLocalParticipantProperty', 'addTrack',
        'removeTrack', 'replaceTrack', 'setReceiverConstraints', 'setSenderVideoConstraint',
        'sendTextMessage', 'muteParticipant', 'kickParticipant', 'grantOwner', 'lock', 'unlock',
        'joinLobby', 'enableLobby', 'disableLobby', 'lobbyApproveAccess', 'lobbyDenyAccess',
        'getTranscriptionStatus', 'getMetadataHandler', 'dial', 'sendEndpointMessage'
    ]


    let connection = null
    let conference = null
    let audioTrack = null
    let videoTrack = null
    let desktopTrack = null
    let requestedReceiverConstraints = null
    let maxVideoHeight = null  // Not selected by GOnnect yet
    let isOnHold = false
    let sentTracks = ''
    let sentDevices = ''
    let isLeaving = false
    let isTranscriptionReported = null

    // Serializes camera changes (track creation is asynchronous)
    let videoChange = Promise.resolve()
    let audioChange = Promise.resolve()
    let screenSharingChange = Promise.resolve()
    let noiseSuppression = null

    // Remote audio track -> element playing it
    const remoteAudioElements = new Map()

    control.on('leave', leave)
    control.on('setAudioMuted', message => setAudioMuted(message.isMuted))
    control.on('setVideoMuted', message => {
        videoChange = videoChange.then(() => setVideoMuted(message.isMuted))
    })
    control.on('setAudioInputDevice', message => {
        audioChange = audioChange.then(() => setAudioInputDevice(message.deviceId))
    })
    control.on('setNoiseSuppression', message => {
        audioChange = audioChange.then(() => setNoiseSuppression(message.isEnabled))
    })
    control.on('setTranscriptionRequested', message => {
        setTranscriptionRequested(message.isRequested)
    })
    control.on('setAudioOutputDevice', message => setAudioOutputDevice(message.deviceId))
    control.on('kickParticipant', message => conference?.kickParticipant(message.participantId))
    control.on('grantModerator', message => conference?.grantOwner(message.participantId))
    control.on('muteAll', muteAll)
    control.on('setHandRaised', message => setHandRaised(message.isRaised))
    control.on('lowerHand', message => lowerHand(message.participantId))
    control.on('lowerAllHands', lowerAllHands)
    control.on('sendMessage', message => conference?.sendTextMessage(message.text))
    control.on('joinWithPassword', message => conference?.join(message.password))
    control.on('setRoomPassword', message => setRoomPassword(message.password))
    control.on('setLobbyEnabled', message => setLobbyEnabled(message.isEnabled))
    control.on('answerLobbyUser', message => answerLobbyUser(message.participantId, message.isApproved))
    control.on('receiverConstraints', message => {
        requestedReceiverConstraints = message
        applyReceiverConstraints()
    })
    control.on('setVideoQuality', message => setVideoQuality(message.maxHeight))
    control.on('endConference', endConference)
    control.on('setOnHold', message => setOnHold(message.isOnHold))
    control.on('setScreenSharing', message => changeScreenSharing(message.isSharing))

    if (typeof JitsiMeetJS === 'undefined' || typeof config === 'undefined') {
        fail('libraryNotLoaded')
        return
    }

    const missingApi = missingLibraryApi()
    if (missingApi.length > 0) {
        failIncompatible(missingApi)
        return
    }

    connect()

    function connect() {
        JitsiMeetJS.setLogLevel(JitsiMeetJS.logLevels.WARN)
        JitsiMeetJS.init({ ...config })

        connection = new JitsiMeetJS.JitsiConnection(null, 
                                                     settings.jwt || null,
                                                     { ...config, serviceUrl: serviceUrl() })

        const events = JitsiMeetJS.events.connection
        connection.addEventListener(events.CONNECTION_ESTABLISHED, () => {
            // Resumed conference
            if (conference) {
                console.info('GOnnect session connection resumed')
                return
            }

            joinConference().catch(error => {
                console.error('GOnnect session join error:', error?.stack ?? error)
                fail('conference.setupFailed')
            })
        })
        // Library tried to resume connection on its own
        connection.addEventListener(events.CONNECTION_FAILED, error => fail(error))
        connection.addEventListener(events.CONNECTION_DISCONNECTED, () => {
            if (!isLeaving) {
                fail('connection.disconnected')
            }
        })

        connection.connect({ name: roomName })
    }

    function serviceUrl() {
        const url = config.websocket || config.bosh
        const scheme = config.websocket ? 'wss:' : 'https:'
        const absoluteUrl = url.startsWith('//') ? `${scheme}${url}` : url
        const separator = absoluteUrl.includes('?') ? '&' : '?'
        return `${absoluteUrl}${separator}room=${encodeURIComponent(roomName)}`
    }

    async function joinConference() {
        conference = connection.initJitsiConference(roomName, conferenceOptions())

        const missingMethods = requiredConferenceMethods.filter(name => typeof conference[name] !== 'function')
        if (missingMethods.length > 0) {
            failIncompatible(missingMethods.map(name => `JitsiConference.${name}`))
            return
        }

        applyReceiverConstraints()

        const events = JitsiMeetJS.events.conference

        // Catch and show errors before they reach the library
        const on = (event, handler) => conference.on(event, (...args) => {
            try {
                handler(...args)
            } catch (error) {
                console.error('GOnnect session event handler failed:', error?.stack ?? error)
            }
        })

        on(events.CONFERENCE_JOINED, () => {
            control.send({
                type: 'joined',
                participantId: conference.myUserId(),
                role: conference.getRole()
            })
            reportAudioMuted()
            reportTranscription()
        })

        on(events.USER_ROLE_CHANGED, (participantId, role) => {
            control.send({
                type: 'roleChanged',
                participantId,
                role
            })
        })

        on(events.USER_JOINED, (participantId, participant) => {
            if (participant.isHidden()) {
                // Transcriber, recorder, etc.
                return
            }

            const identity = participant.getIdentity?.()
            control.send({
                type: 'userJoined',
                participantId,
                displayName: displayNameOf(participant),
                role: participant.getRole(),
                isAuthenticated: Boolean(identity),
                email: identity?.user?.email ?? ''
            })
        })

        on(events.USER_LEFT, participantId => {
            control.send({
                type: 'userLeft',
                participantId
            })
            reportTracks()
        })

        on(events.DISPLAY_NAME_CHANGED, (participantId, displayName) => {
            const participant = conference.getParticipantById(participantId)
            if (!participant || participant.isHidden()) {
                return
            }

            control.send({
                type: 'displayNameChanged',
                participantId,
                displayName: displayNameOf(participant, displayName)
            })
        })

        on(events.PARTICIPANT_PROPERTY_CHANGED, (participant, name, oldValue, value) => {
            if (name === 'raisedHand') {
                reportHandRaised(participant.getId(), handRaisedTimestamp(value))
            }
        })

        // When moderator wants to lower hand of someone else, an endpoint message is sent to that
        // peer who then sends the hand raise update
        on(events.ENDPOINT_MESSAGE_RECEIVED, (participant, data) => {
            if (data?.name === 'lower-hand-message'
                && participant.isModerator()
                && !config.raisedHands?.disableLowerHandByModerator) {

                setHandRaised(false)
            }

            if (participant?.isHidden()) {
                reportTranscriptionResult(data)
            }
        })
        on(events.NON_PARTICIPANT_MESSAGE_RECEIVED, (id, data) => {
            if (id === transcriberId) {
                reportTranscriptionResult(data)
            }
        })
        on(events.TRANSCRIPTION_STATUS_CHANGED, reportTranscription)
        on(events.METADATA_UPDATED, reportTranscription)

        on(events.DOMINANT_SPEAKER_CHANGED, participantId => {
            control.send({ type: 'dominantSpeaker', participantId })
        })

        on(events.MESSAGE_RECEIVED, (participantId, text, stamp, displayName) => {
            // Own messages are also received but already shown by GOnnect
            if (participantId === conference.myUserId()) {
                return
            }

            const sender = conference.getParticipantById(participantId)

            control.send({
                type: 'messageReceived',
                participantId: participantId || displayName,
                displayName: sender ? displayNameOf(sender, displayName) : displayName ?? '',
                text,
                timestamp: messageTimestamp(stamp),
                isFromHistory: Boolean(stamp)
            })
        })

        // TODO: support private messages
        on(events.PRIVATE_MESSAGE_RECEIVED, participantId => {
            console.info('GOnnect session ignores private message from', participantId)
        })

        on(events.KICKED, () => fail('conference.kicked'))

        // Connection means media connection to bridge (ICE)
        on(events.CONNECTION_INTERRUPTED, () => {
            control.send({ type: 'mediaConnectionChanged', isInterrupted: true })
        })
        on(events.CONNECTION_RESTORED, () => {
            control.send({ type: 'mediaConnectionChanged', isInterrupted: false })
        })

        // Can be reported right after joining a locked room
        on(events.LOCK_STATE_CHANGED, isLocked => {
            control.send({ type: 'roomLockChanged', isLocked })
        })

        // Reported right after joining room with lobby
        on(events.MEMBERS_ONLY_CHANGED, isEnabled => {
            control.send({ type: 'lobbyChanged', isEnabled })
        })

        // Only moderators see lobby
        on(events.LOBBY_USER_JOINED, (participantId, displayName) => {
            control.send({ type: 'lobbyUserJoined', participantId, displayName: displayName ?? '' })
        })
        on(events.LOBBY_USER_LEFT, participantId => {
            control.send({ type: 'lobbyUserLeft', participantId })
        })

        on(events.CONFERENCE_FAILED, error => {
            const errors = JitsiMeetJS.errors.conference

            // Ask again on wrong password
            if (error === errors.PASSWORD_REQUIRED) {
                control.send({ type: 'passwordRequired' })
                return
            }

            // Once a moderator lets this client in, the library joins on its own
            if (error === errors.MEMBERS_ONLY_ERROR) {
                joinLobby()
                return
            }
            fail(error)
        })
        on(events.TRACK_ADDED, track => {
            playRemoteAudio(track)
            watchRemoteVideo(track)
            reportParticipantMuted(track)
            reportTracks()
        })
        on(events.TRACK_REMOVED, track => {
            stopRemoteAudio(track)
            reportParticipantMuted(track)
            reportTracks()
        })
        on(events.TRACK_MUTE_CHANGED, track => {
            reportParticipantMuted(track)
            reportTracks()
        })
        on(events.PARTICIPANT_SOURCE_UPDATED, reportTracks)

        conference.setDisplayName(settings.displayName)

        audioTrack = await createAudioTrack(undefined, settings.isAudioMuted)
        if (audioTrack) {
            await conference.addTrack(audioTrack)
        }
        reportNoiseSuppression()

        conference.join()

        reportDevices()
        JitsiMeetJS.mediaDevices.addEventListener(
            JitsiMeetJS.events.mediaDevices.DEVICE_LIST_CHANGED, reportDevices)
    }

    function setTranscriptionRequested(isRequested) {
        if (!conference) {
            return
        }

        conference.setLocalParticipantProperty('requestingTranscription', isRequested)

        const metadataHandler = conference.getMetadataHandler()
        if (metadataHandler.getMetadata()?.asyncTranscription) {
            metadataHandler.setMetadata(recordingMetadataKey, isRequested
                                                              ? { isTranscribingEnabled: true }
                                                              : { isRecordingRequested: false, isTranscribingEnabled: false })
            return
        }

        if (isRequested && !isTranscriptionOn(conference.getTranscriptionStatus())) {
            Promise.resolve(conference.dial(transcriberDialNumber)).catch(error => {
                console.error('GOnnect session cannot invite transcriber:',
                    error?.outerHTML ?? error?.message ?? error)
            })
        }
    }

    function isTranscriptionOn(status) {
        return String(status).toLowerCase() === 'on'
    }

    function isTranscriptionActive() {
        const metadata = conference.getMetadataHandler().getMetadata()

        return isTranscriptionOn(conference.getTranscriptionStatus()) || Boolean(metadata?.[recordingMetadataKey]?.isTranscribingEnabled)
    }

    function reportTranscription() {
        const isActive = isTranscriptionActive()
        if (isActive === isTranscriptionReported) {
            return
        }

        isTranscriptionReported = isActive
        control.send({
            type: 'transcriptionChanged',
            isActive
        })
    }

    function reportTranscriptionResult(json) {
        const text = json?.transcript?.[0]?.text
        if (json?.type !== 'transcription-result' || !json.message_id || !text) {
            return
        }

        control.send({
            type: 'transcriptionReceived',
            messageId: json.message_id,
            participantId: json.participant?.id ?? '',
            displayName: json.participant?.name ?? '',
            language: json.language ?? '',
            text,
            isFinal: !json.is_interim
        })
    }

    function conferenceOptions() {
        const codecPreferenceOrder = settings.videoCodecs
        return {
            ...config,
            videoQuality: { ...config.videoQuality, codecPreferenceOrder },
            p2p: { ...config.p2p, codecPreferenceOrder }
        }
    }

    function applyReceiverConstraints() {
        if (!conference || !requestedReceiverConstraints) {
            return 
        }

        const { constraints, onStageSources } = requestedReceiverConstraints
        const isAudioOnly = maxVideoHeight === 0
        conference.setReceiverConstraints({
            lastN: isAudioOnly ? 0 : (config.channelLastN ?? -1),
            defaultConstraints: { maxHeight: 0 },
            constraints: cappedConstraints(constraints),
            onStageSources: isAudioOnly ? [] : onStageSources,
            selectedSources: []
        })
    }

    // Quality chosen in GOnnect limits tile requests
    function cappedConstraints(constraints) {
        if (!maxVideoHeight) {
            return constraints
        }

        return Object.fromEntries(Object.entries(constraints)
            .map(([ sourceName, constraint ]) =>
                [ sourceName, { ...constraint,
                                maxHeight: Math.min(constraint.maxHeight, maxVideoHeight) }]
        ))
    }

    function setVideoQuality(maxHeight) {
        maxVideoHeight = maxHeight
        applyReceiverConstraints()

        if (conference && maxHeight > 0) {
            conference.setSenderVideoConstraint(maxHeight).catch(error =>
                console.error('GOnnet session cannot limit sent video:', error?.message ?? error))
        }
    }

    async function endConference() {
        try {
            if (conference?.isModerator()) {
                conference?.end()
            }
        } catch (error) {
            console.error('GOnnect session cannot end conference:', error?.message ?? error)
        }
        await leave()
    }

    function watchRemoteVideo(track) {
        if (track.isLocal() || !track.isVideoTrack()) {
            return
        }

        const events = JitsiMeetJS.events.track
        track.addEventListener(events.TRACK_VIDEOTYPE_CHANGED, reportTracks)
        track.addEventListener(events.TRACK_OWNER_SET, reportTracks)
    }

    function reportTracks() {
        if (!conference) {
            return
        }

        const tracks = conference.getParticipants()
            .flatMap(participant => participant.getTracksByMediaType('video'))
            .filter(track => track.getSourceName())
            .map(track => ({
                trackId: track.getTrack().id,
                sourceName: track.getSourceName(),
                participantId: track.getParticipantId(),
                videoType: track.getVideoType(),
                isMuted: track.isMuted()
            }))

        const message = { type: 'tracks', tracks }
        const snapshot = JSON.stringify(message)
        if (snapshot !== sentTracks) {
            sentTracks = snapshot
            control.send(message)
        }
    }

    function muteAll() {
        conference?.getParticipants()
            .filter(participant => !participant.isHidden())
            .forEach(participant => conference.muteParticipant(participant.getId(), 'audio'))
    }

    // Count participant without track as muted
    function reportParticipantMuted(track) {
        if (track.isLocal()) {
            return
        }

        const participant = conference.getParticipantById(track.getParticipantId())
        if (!participant || participant.isHidden()) {
            return
        }

        const cameraTracks = participant.getTracksByMediaType('video')
            .filter(cameraTrack => cameraTrack.getVideoType() === 'camera')

        control.send({
            type: 'participantMuted',
            participantId: participant.getId(),
            isAudioMuted: participant.isAudioMuted(),
            isVideoMuted: cameraTracks.every(cameraTrack => cameraTrack.isMuted())
        })
    }

    // Timestamp is ms since epoch or 0 if hand lowered (true|false from older clients)
    function handRaisedTimestamp(value) {
        if (value === 'true') {
            return Date.now()
        }

        const timestamp = parseInt(value, 10)
        return Number.isNaN(timestamp) ? 0 : timestamp
    }

    function displayNameOf(participant, fallback = participant.getDisplayName()) {
        return participant.getIdentity()?.user?.name || fallback || ''
    }

    function messageTimestamp(stamp) {
        const timestamp = stamp ? new Date(stamp).getTime() : NaN
        return Number.isNaN(timestamp) ? Date.now() : timestamp
    }

    function setRoomPassword(password) {
        if (!conference) {
            return
        }

        const change = password ? conference.lock(password) : conference.unlock()
        change.catch(error => {
            console.error('GOnnect session cannot set room password:', error)
        })
    }

    async function joinLobby() {
        try {
            await conference.joinLobby(settings.displayName, '')
            control.send({ type: 'lobbyWaiting' })
        } catch (error) {
            console.error('GOnnect session cannot join lobby:', error)
            fail('conference.lobbyFailed')
        }
    }

    function setLobbyEnabled(isEnabled) {
        if (!conference) {
            return
        }

        if (isEnabled) {
            conference.enableLobby().catch(error => {
                console.error('GOnnect session cannot enable lobby:', error)
            })
        } else {
            conference.disableLobby()
        }
    }

    function answerLobbyUser(participantId, isApproved) {
        if (!conference) {
            return
        }

        if (isApproved) {
            conference.lobbyApproveAccess(participantId)
        } else {
            conference.lobbyDenyAccess(participantId)
        }
    }

    // Local participant has no property event
    function setHandRaised(isRaised) {
        if (!conference) {
            return
        }

        const timestamp = isRaised ? Date.now() : 0
        conference.setLocalParticipantProperty('raisedHand', timestamp)
        reportHandRaised(conference.myUserId(), timestamp)
    }

    // Lower hand of another participant
    function lowerHand(participantId) {
        if (!conference) {
            return
        }

        if (participantId === conference.myUserId()) {
            setHandRaised(false)
        } else if (conference.isModerator()) {
            conference.sendEndpointMessage(participantId, { name: 'lower-hand-message' })
        }
    }

    function lowerAllHands() {
        if (!conference?.isModerator()) {
            return
        }

        conference.sendEndpointMessage('', { name: 'lower-hand-message' })
        setHandRaised(false)
    }

    function reportHandRaised(participantId, timestamp) {
        control.send({ type: 'handRaised', participantId, timestamp })
    }

    async function createAudioTrack(deviceId, isMuted) {
        try {
            const [ track ] = await JitsiMeetJS.createLocalTracks({ devices: [ 'audio' ],
                                                                    micDeviceId: deviceId })
            await applyNoiseSuppression(track)
            if (isMuted) {
                await track.mute()
            }

            track.addEventListener(JitsiMeetJS.events.track.TRACK_MUTE_CHANGED, () => {
                if (track === audioTrack) {
                    reportAudioMuted()
                }
            })
            return track
        } catch (error) {
            console.error('GOnnect session microphone not available:', error?.message ?? error)
            return null
        }
    }

    function reportAudioMuted() {
        if (audioTrack) {
            control.send({
                type: 'audioMuted',
                isMuted: audioTrack.isMuted()
            })
        }
    }

    async function setAudioMuted(isMuted) {
        if (!audioTrack) {
            return
        }

        // GOnnect waits for confirmation (even if nothing changed)
        if (audioTrack.isMuted() === isMuted) {
            reportAudioMuted()
            return
        }

        try {
            if (isMuted) {
                await audioTrack.mute()
            } else {
                await audioTrack.unmute()
            }
        } catch (error) {
            console.error('GOnnect session cannot change microphone mute', error?.message ?? error)
            reportAudioMuted()
        }
    }

    async function setAudioInputDevice(deviceId) {
        if (!conference || audioTrack?.getDeviceId() === deviceId) {
            return
        }

        const isMuted = audioTrack?.isMuted() ?? settings.isAudioMuted
        const track = await createAudioTrack(deviceId, isMuted)
        if (!track) {
            return
        }

        const previousTrack = audioTrack
        audioTrack = track
        await conference.replaceTrack(previousTrack, track)
        await previousTrack?.dispose()
        reportNoiseSuppression()
    }

    async function setNoiseSuppression(isEnabled) {
        noiseSuppression = isEnabled
        try {
            await applyNoiseSuppression(audioTrack)
        } catch (error) {
            console.error('GOnnect session cannot change noise suppression:', error?.message ?? error)
        }
        reportNoiseSuppression()
    }

    // Reopen microphone
    async function applyNoiseSuppression(track) {
        if (!track || noiseSuppression === null || isNoiseSuppressionActive(track) === noiseSuppression) {
            return
        }

        await track.applyConstraints({
            autoGainControl: !config.disableAGC && !config.disableAP,
            echoCancellation: !config.disableAEC && !config.disableAP,
            noiseSuppression
        })
    }

    function isNoiseSuppressionActive(track) {
        return Boolean(track.getTrack().getSettings().noiseSuppression)
    }

    function reportNoiseSuppression() {
        if (audioTrack) {
            control.send({
                type: 'noiseSuppressionChanged', 
                isEnabled: isNoiseSuppressionActive(audioTrack)
            })
        }
    }

    async function setVideoMuted(isMuted) {
        try {
            if (!videoTrack && !isMuted) {
                const track = await createVideoTrack()
                try {
                    await conference.addTrack(track)
                    videoTrack = track
                } catch (error) {
                    await track.dispose()
                    throw error
                }
            } else if (videoTrack && videoTrack.isMuted() !== isMuted) {
                await (isMuted ? videoTrack.mute() : videoTrack.unmute())
            }
        } catch (error) {
            console.error('GOnnect session cannot change camera:', error?.message ?? error)
        }

        reportVideoMuted()
    }

    async function createVideoTrack() {
        const [ track ] = await JitsiMeetJS.createLocalTracks({
            devices: [ 'video' ],
            cameraDeviceId,
            resolution: config.resolution ?? 720
        })

        track.addEventListener(JitsiMeetJS.events.track.TRACK_MUTE_CHANGED, () => {
            if (track === videoTrack) {
                reportVideoMuted()
            }
        })
        return track
    }

    function reportVideoMuted() {
        control.send({
            type: 'videoMuted',
            isMuted: !videoTrack || videoTrack.isMuted()
        })
    }

    function setAudioOutputDevice(deviceId) {
        JitsiMeetJS.mediaDevices.setAudioOutputDevice(deviceId).catch(error => {
            console.error('GOnnect session cannot set audio output', error?.message ?? error)
        })
    }

    function reportDevices() {
        JitsiMeetJS.mediaDevices.enumerateDevices(devices => {
            const toDevice = device => ({
                deviceId: device.deviceId,
                groupId: device.groupId,
                label: device.label
            })

            const message = {
                type: 'devices',
                audioInputs: devices.filter(device => device.kind === 'audioinput').map(toDevice),
                audioOutputs: devices.filter(device => device.kind === 'audiooutput').map(toDevice)
            }

            const snapshot = JSON.stringify(message)
            if (snapshot !== sentDevices) {
                sentDevices = snapshot
                control.send(message)
            }
        })
    }

    function playRemoteAudio(track) {
        if (track.isLocal() || track.getType() !== 'audio') {
            return
        }

        const element = document.createElement('audio')
        element.autoplay = true
        element.muted = isOnHold
        document.body.appendChild(element)
        track.attach(element)
        remoteAudioElements.set(track, element)
    }

    function stopRemoteAudio(track) {
        const element = remoteAudioElements.get(track)
        if (!element) {
            return
        }

        track.detach(element)
        element.remove()
        remoteAudioElements.delete(track)
    }

    function setOnHold(isHeld) {
        isOnHold = isHeld
        remoteAudioElements.forEach(element => {
            element.muted = isHeld
        })
    }

    function changeScreenSharing(isSharing) {
        screenSharingChange = screenSharingChange.then(() => setScreenSharing(isSharing))
    }

    async function setScreenSharing(isSharing) {
        try {
            if (isSharing && !desktopTrack) {
                const track = await createDesktopTrack()
                try {
                    await conference.addTrack(track)
                    desktopTrack = track
                } catch (error) {
                    await track.dispose()
                    throw error
                }
            } else if (!isSharing && desktopTrack) {
                const track = desktopTrack
                desktopTrack = null
                await conference.removeTrack(track)
                await track.dispose()
            }
        } catch (error) {
            // Can also happen if user cancels screen picker
            console.error('GOnnect session cannot change screen sharing:', error?.message ?? error)
        }

        control.send({ type: 'screenSharing', isSharing: Boolean(desktopTrack) })
    }

    async function createDesktopTrack() {
        const tracks = await JitsiMeetJS.createLocalTracks({ devices: [ 'desktop' ] })

        const track = tracks.find(candidate => candidate.getType() === 'video')
        await Promise.all(tracks.filter(candidate => candidate !== track)
                                .map(candidate => candidate.dispose()))

        if (!track) {
            throw new Error('No desktop video track')
        }

        // Sharing stopped outside of GOnnect, such as desktop environment
        track.addEventListener(JitsiMeetJS.events.track.LOCAL_TRACK_STOPPED, () => {
            if (track === desktopTrack) {
                changeScreenSharing(false)
            }
        })

        return track
    }

    async function leave() {
        isLeaving = true

        try {
            await conference?.leave()
        } catch (error) {
            console.warn('GOnnect session: leaving failed', error?.message ?? error)
        }
        await audioTrack?.dispose()
        await videoTrack?.dispose()
        await desktopTrack?.dispose()
        connection?.disconnect()
    }

    function missingLibraryApi() {
        const missing = requiredLibraryApi.filter(path => {
            const value = path.split('.').reduce((object, key) => object?.[key], JitsiMeetJS)
            return value === undefined
        })

        if (!config.websocket && !config.bosh) {
            missing.push('config.websocket or config.bosh')
        }
        return missing
    }

    function failIncompatible(missing) {
        console.error('GOnnect session misses lib-jitsi-meet API:', missing.join(', '))
        fail('libraryIncompatible')
    }

    function fail(reason) {
        console.error('GOnnect session failed:', reason)
        control.send({ type: 'failed', reason })
    }

    function createControl() {
        const query = new URLSearchParams({ token: settings.token })
        const socket = new WebSocket(`${settings.endpoint}/control?${query}`)
        const pendingMessages = []
        const handlers = {}

        socket.onopen = () => pendingMessages.splice(0).forEach(message => socket.send(message))
        socket.onmessage = event => {
            try {
                const message = JSON.parse(event.data)
                handlers[message.type]?.(message)
            } catch (error) {
                console.error('GOnnect session invalid control message:', error.message)
            }
        }
        socket.onclose = () => console.warn('GOnnect session control connection closed')

        return {
            send: message => {
                const text = JSON.stringify(message)
                if (socket.readyState === WebSocket.OPEN) {
                    socket.send(text)
                } else {
                    pendingMessages.push(text)
                }
            },
            on: (type, handler) => {
                handlers[type] = handler
            }
        }
    }
})()
