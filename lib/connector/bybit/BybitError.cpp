#include "BybitError.h"

#include "utils/Error.h"

namespace core::bybit {
    std::string_view BybitError::what() const noexcept {
        switch (m_code) {
            case 0:      return "OK";
            case 10001:  return "Request parameter error";
            case 10002:  return "Request timestamp expired";
            case 10003:  return "API key is invalid";
            case 10004:  return "Error sign, please check your signature generation";
            case 10005:  return "Permission denied";
            case 10006:  return "Too many visits";
            case 10007:  return "User authentication failed";
            case 10010:  return "IP not allowed";
            case 10016:  return "Server error";
            case 10017:  return "Route not found";
            case 10018:  return "Request too large";
            case 10027:  return "Trading is banned";
            case 110001: return "Order does not exist";
            case 110003: return "Order price is out of permissible range";
            case 110004: return "Wallet balance is insufficient";
            case 110005: return "Position is in wrong mode";
            case 110006: return "Qty exceeds maximum allowed value";
            case 110007: return "Order has been cancelled or filled";
            case 110008: return "Order has been filled";
            case 110012: return "Insufficient available balance";
            case 110013: return "Cannot set trading stop for this symbol";
            case 110014: return "Position qty is zero";
            case 110015: return "Leverage is not modified";
            case 110017: return "Reduce only rule not satisfied";
            case 110018: return "User id is illegal";
            case 110019: return "Order id is illegal";
            case 110020: return "Not allowed to do so";
            case 110021: return "Exceeded maximum of open orders";
            case 110022: return "Qty has been limited, cannot modify the order to higher qty";
            case 110025: return "Position mode is not modified";
            case 110026: return "Cross margin mode is not allowed";
            case 170001: return "Internal error";
            case 170007: return "Account balance is insufficient";
            case 170033: return "Margin trading is not allowed";
            case 170034: return "No valid spot amount to borrow";
            case 170035: return "Max borrow amount exceeds";
            case 170036: return "Insufficient borrowable loan limit";
            default: die("unknown Bybit error code {}", m_code);
        }
    }
}
