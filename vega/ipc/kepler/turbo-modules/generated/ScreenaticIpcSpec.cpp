// SPDX-License-Identifier: MIT
#include "ScreenaticIpcSpec.h"

using namespace com::amazon::kepler::turbomodule;

namespace ScreenaticIpcTurboModule {

ScreenaticIpcSpec::ScreenaticIpcSpec() : KeplerTurboModule("ScreenaticIpc") {}

ScreenaticIpcSpec::~ScreenaticIpcSpec() = default;

void ScreenaticIpcSpec::aggregateMethods(MethodAggregator<KeplerTurboModule>& methodAggregator) const noexcept {
  methodAggregator.addMethod("serverStart", &ScreenaticIpcSpec::serverStart);
  methodAggregator.addMethod("notify", &ScreenaticIpcSpec::notify);
  methodAggregator.addMethod("clientConnected", &ScreenaticIpcSpec::clientConnected);
  methodAggregator.addMethod("connect", &ScreenaticIpcSpec::connect);
  methodAggregator.addMethod("connected", &ScreenaticIpcSpec::connected);
  methodAggregator.addMethod("rpc", &ScreenaticIpcSpec::rpc);
  methodAggregator.addMethod("pollControl", &ScreenaticIpcSpec::pollControl);
  methodAggregator.addMethod("readFile", &ScreenaticIpcSpec::readFile);
}

}  // namespace ScreenaticIpcTurboModule
