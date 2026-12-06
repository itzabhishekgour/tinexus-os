// SPDX-License-Identifier: Apache-2.0
#ifndef TINEXUS_SDK_ACTIONS_HPP
#define TINEXUS_SDK_ACTIONS_HPP

#include "common/action_request.hpp"
#include "tinexus/result.hpp"
#include <future>

namespace tinexus {

class ActionService {
public:
    ActionService() = default;
    explicit ActionService(const bool* connected_flag) noexcept : m_connected(connected_flag) {}
    ~ActionService() = default;

    Result<bool> execute(const ActionRequest& req);
    std::future<Result<bool>> execute_async(const ActionRequest& req);

private:
    const bool* m_connected{nullptr};
};

} // namespace tinexus

#endif // TINEXUS_SDK_ACTIONS_HPP
