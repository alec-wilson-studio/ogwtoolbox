#pragma once
// OpenGW Toolbox: the guard's one Windows part, this process's own TCP connections (GetExtendedTcpTable, owner pids).
// Under Proton this needs the nsiproxy driver in the client's wine session: the client session has it (milestone step 0's
// in-client read); an unbooted session does not, and reads as Unreadable, which terminates (fail closed).
#include <winsock2.h>
#include <iphlpapi.h>

#include "Guard.h"

namespace OpenGWGuard {
    // nullopt when the table cannot be read. last_error gets the failing call's result (0 when read). IPv4 rows only (Guard.h).
    inline std::optional<std::vector<Conn>> OwnConnections(unsigned long& last_error)
    {
        std::vector<uint8_t> buf;
        for (int attempt = 0; attempt < 2; ++attempt) { // a table that grew past the slack between the size and the read: once more, then fail closed
            DWORD size = 0;
            last_error = GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
            if (last_error != ERROR_INSUFFICIENT_BUFFER || size == 0) {
                return std::nullopt;
            }
            buf.assign(size + 1024, 0);
            size = static_cast<DWORD>(buf.size());
            last_error = GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
            if (last_error != ERROR_INSUFFICIENT_BUFFER) {
                break;
            }
        }
        if (last_error != NO_ERROR) {
            return std::nullopt;
        }
        const auto table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
        const DWORD me = GetCurrentProcessId();
        std::vector<Conn> out;
        for (DWORD i = 0; i < table->dwNumEntries; ++i) {
            const auto& r = table->table[i];
            if (r.dwOwningPid != me) continue;
            out.push_back({ntohl(r.dwRemoteAddr), ntohs(static_cast<u_short>(r.dwRemotePort)), r.dwState == MIB_TCP_STATE_ESTAB});
        }
        return out;
    }
}
