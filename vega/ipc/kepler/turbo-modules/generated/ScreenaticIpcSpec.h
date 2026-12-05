// SPDX-License-Identifier: MIT
// Written in the form keplerscript-turbomodule-api codegen produces (src/turbo-modules/ScreenaticIpc.ts).

#pragma once

#include <Kepler/turbomodule/ArrayBuffer.h>
#include <Kepler/turbomodule/KeplerTurboModule.h>

#include <string>

namespace ScreenaticIpcTurboModule {

class ScreenaticIpcSpec : public com::amazon::kepler::turbomodule::KeplerTurboModule {
protected:
  ScreenaticIpcSpec();
  virtual ~ScreenaticIpcSpec() = 0;

public:
  void aggregateMethods(com::amazon::kepler::turbomodule::MethodAggregator<KeplerTurboModule>& methodAggregator) const noexcept override;

  virtual std::string serverStart(std::string kind, std::string addr) = 0;
  virtual bool notify(std::string line) = 0;
  virtual bool clientConnected() = 0;
  virtual std::string connect(std::string kind, std::string addr) = 0;
  virtual bool connected() = 0;
  virtual std::string rpc(std::string line, double timeoutMs) = 0;
  virtual std::string pollControl() = 0;
  virtual std::string readFile(std::string path) = 0;
};

}  // namespace ScreenaticIpcTurboModule
