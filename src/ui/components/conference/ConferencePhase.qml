pragma ComponentBehavior: Bound

import QtQml

QtObject {
    enum Phase {
        Idle,
        Preparing,
        Authenticating,
        WaitingInLobby,
        InConference,
        Leaving
    }
}
