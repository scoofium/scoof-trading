#include "OkxError.h"

#include "utils/Error.h"

namespace core::okx {
    std::string_view OkxError::what() const noexcept {
        switch (m_code) {
            case 1:     return "Operation failed";
            case 2:     return "Bulk operation partially succeeded";
            case 50000: return "Body for POST request cannot be empty";
            case 50100: return "API frozen, please contact customer service";
            case 50101: return "APIKey does not match current environment";
            case 50011: return "Too Many Requests";
            case 51000: return "Parameter {param0} error";
            case 51054: return "Request timed out. Please try again";
            default: die("unknown error code {}", m_code);
        }
    }
}