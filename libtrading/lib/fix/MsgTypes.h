#pragma once

#include <string_view>

namespace scoof::fix::msg_type {
    inline constexpr std::string_view Heartbeat = "0";
    inline constexpr std::string_view TestRequest = "1";
    inline constexpr std::string_view ResendRequest = "2";
    inline constexpr std::string_view Reject = "3";
    inline constexpr std::string_view SequenceReset = "4";
    inline constexpr std::string_view Logout = "5";
    inline constexpr std::string_view ExecutionReport = "8";
    inline constexpr std::string_view OrderCancelReject = "9";
    inline constexpr std::string_view Logon = "A";
    inline constexpr std::string_view NewOrderSingle = "D";
    inline constexpr std::string_view OrderCancelRequest = "F";
    inline constexpr std::string_view OrderCancelReplaceRequest = "G";
    inline constexpr std::string_view OrderStatusRequest = "H";
    inline constexpr std::string_view MarketDataRequest = "V";
    inline constexpr std::string_view MarketDataSnapshotFullRefresh = "W";
    inline constexpr std::string_view MarketDataIncrementalRefresh = "X";
    inline constexpr std::string_view MarketDataRequestReject = "Y";
    inline constexpr std::string_view BusinessMessageReject = "j";
}
