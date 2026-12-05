// SPDX-License-Identifier: MIT
module.exports = {
  dependency: {
    platforms: {
      kepler: {
        autolink: {
          ScreenaticIpc: {
            libraryName: 'libScreenaticIpc.so',
            linkDynamic: true,
            provider: 'application',
            components: [],
            turbomodules: ['ScreenaticIpc'],
          },
        },
      },
    },
  },
};
