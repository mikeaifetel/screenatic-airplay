// SPDX-License-Identifier: MIT
#pragma once

#include "generated/ScreenaticIpcSpec.h"

namespace ScreenaticIpcTurboModule {

class ScreenaticIpc : public ScreenaticIpcSpec {
public:
  ScreenaticIpc();
  ~ScreenaticIpc() noexcept;

  std::string serverStart(std::string kind, std::string addr) override;
  bool notify(std::string line) override;
  bool clientConnected() override;
  std::string connect(std::string kind, std::string addr) override;
  bool connected() override;
  std::string rpc(std::string line, double timeoutMs) override;
  std::string pollControl() override;
  std::string readFile(std::string path) override;
};

}  // namespace ScreenaticIpcTurboModule
