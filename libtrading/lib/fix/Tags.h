#pragma once

#include <cstdint>

namespace scoof::fix {
    using Tag = std::uint32_t;
}

namespace scoof::fix::tag {
    // Standard header and trailer
    inline constexpr Tag BeginString = 8;
    inline constexpr Tag BodyLength = 9;
    inline constexpr Tag CheckSum = 10;
    inline constexpr Tag MsgSeqNum = 34;
    inline constexpr Tag MsgType = 35;
    inline constexpr Tag PossDupFlag = 43;
    inline constexpr Tag SenderCompID = 49;
    inline constexpr Tag SenderSubID = 50;
    inline constexpr Tag SendingTime = 52;
    inline constexpr Tag TargetCompID = 56;
    inline constexpr Tag TargetSubID = 57;
    inline constexpr Tag Signature = 89;
    inline constexpr Tag SecureDataLen = 90;
    inline constexpr Tag SecureData = 91;
    inline constexpr Tag SignatureLength = 93;
    inline constexpr Tag RawDataLength = 95;
    inline constexpr Tag RawData = 96;
    inline constexpr Tag PossResend = 97;
    inline constexpr Tag OrigSendingTime = 122;

    // Session
    inline constexpr Tag BeginSeqNo = 7;
    inline constexpr Tag EndSeqNo = 16;
    inline constexpr Tag NewSeqNo = 36;
    inline constexpr Tag RefSeqNum = 45;
    inline constexpr Tag Text = 58;
    inline constexpr Tag EncryptMethod = 98;
    inline constexpr Tag HeartBtInt = 108;
    inline constexpr Tag TestReqID = 112;
    inline constexpr Tag GapFillFlag = 123;
    inline constexpr Tag ResetSeqNumFlag = 141;
    inline constexpr Tag SessionRejectReason = 373;
    inline constexpr Tag Username = 553;
    inline constexpr Tag Password = 554;
    inline constexpr Tag DefaultApplVerID = 1137;

    // Orders and executions
    inline constexpr Tag Account = 1;
    inline constexpr Tag AvgPx = 6;
    inline constexpr Tag ClOrdID = 11;
    inline constexpr Tag CumQty = 14;
    inline constexpr Tag Currency = 15;
    inline constexpr Tag ExecID = 17;
    inline constexpr Tag ExecInst = 18;
    inline constexpr Tag SecurityIDSource = 22;
    inline constexpr Tag LastPx = 31;
    inline constexpr Tag LastQty = 32;
    inline constexpr Tag OrderID = 37;
    inline constexpr Tag OrderQty = 38;
    inline constexpr Tag OrdStatus = 39;
    inline constexpr Tag OrdType = 40;
    inline constexpr Tag OrigClOrdID = 41;
    inline constexpr Tag Price = 44;
    inline constexpr Tag SecurityID = 48;
    inline constexpr Tag Side = 54;
    inline constexpr Tag Symbol = 55;
    inline constexpr Tag TimeInForce = 59;
    inline constexpr Tag TransactTime = 60;
    inline constexpr Tag StopPx = 99;
    inline constexpr Tag ExDestination = 100;
    inline constexpr Tag CxlRejReason = 102;
    inline constexpr Tag OrdRejReason = 103;
    inline constexpr Tag MinQty = 110;
    inline constexpr Tag MaxFloor = 111;
    inline constexpr Tag ExpireTime = 126;
    inline constexpr Tag ExecType = 150;
    inline constexpr Tag LeavesQty = 151;
    inline constexpr Tag SecurityType = 167;
    inline constexpr Tag SecurityExchange = 207;
    inline constexpr Tag CxlRejResponseTo = 434;

    // Market data
    inline constexpr Tag NoRelatedSym = 146;
    inline constexpr Tag MDReqID = 262;
    inline constexpr Tag SubscriptionRequestType = 263;
    inline constexpr Tag MarketDepth = 264;
    inline constexpr Tag MDUpdateType = 265;
    inline constexpr Tag NoMDEntryTypes = 267;
    inline constexpr Tag NoMDEntries = 268;
    inline constexpr Tag MDEntryType = 269;
    inline constexpr Tag MDEntryPx = 270;
    inline constexpr Tag MDEntrySize = 271;
    inline constexpr Tag MDEntryDate = 272;
    inline constexpr Tag MDEntryTime = 273;
    inline constexpr Tag MDEntryID = 278;
    inline constexpr Tag MDUpdateAction = 279;
}

namespace scoof::fix {
    // Length fields announce how many bytes the data field right after them holds, and
    // that data may itself contain SOH. Returns the data tag, or zero for other tags.
    [[nodiscard]]
    constexpr Tag data_tag_for(const Tag length_tag) noexcept {
        switch (length_tag) {
            case 90:   // SecureDataLen -> SecureData
            case 95:   // RawDataLength -> RawData
            case 212:  // XmlDataLen -> XmlData
            case 348:  // EncodedIssuerLen
            case 350:  // EncodedSecurityDescLen
            case 352:  // EncodedListExecInstLen
            case 354:  // EncodedTextLen
            case 356:  // EncodedSubjectLen
            case 358:  // EncodedHeadlineLen
            case 360:  // EncodedAllocTextLen
            case 362:  // EncodedUnderlyingIssuerLen
            case 364:  // EncodedUnderlyingSecurityDescLen
            case 445:  // EncodedListStatusTextLen
            case 618:  // EncodedLegIssuerLen
            case 621:  // EncodedLegSecurityDescLen
                return length_tag + 1;
            case 93:   // SignatureLength -> Signature
                return 89;
            default:
                return 0;
        }
    }
}
