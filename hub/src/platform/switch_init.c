/*
    Copyright 2019 natinusala
    Copyright 2019 WerWolv
    Copyright 2019 p-sam

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.
*/

#include <stdio.h>
#include <switch.h>
#include <unistd.h>

// Cópia do switch_wrapper.c do borealis (Apache-2.0) com rede igual no modo
// aplicativo e no modo applet (álbum): o borealis usava 2 sessões e buffers
// mínimos no applet, o que deixava o download do catálogo lento a ponto de
// estourar o tempo limite. O MIL Hub baixa catálogo e capas em paralelo.

static int nxlink_sock = -1;

// libnx só envia ao sistema os comandos de saída de aplicativo quando roda como
// NSO; carregado pelo hbloader do atalho (NRO), volta ao carregador, que reabre o
// app. Com 1, o libnx encerra o aplicativo do jeito oficial (sem o aviso
// "o software foi fechado porque ocorreu um erro", que o svcExitProcess causava).
u32 __nx_applet_exit_mode = 0;

void hubRequestExitToHome(void)
{
    __nx_applet_exit_mode = 1;
}

void userAppInit()
{
    printf("userAppInit\n");
    appletLockExit();

    // Init network
    SocketInitConfig cfg = *(socketGetDefaultInitConfig());
    cfg.num_bsd_sessions = 8; // catálogo + 3 capas + fila de downloads
    cfg.sb_efficiency    = 4;
    socketInitialize(&cfg);

#ifdef DEBUG
    nxlink_sock = nxlinkStdio();
#endif

    romfsInit();
    plInitialize(PlServiceType_User);
    setsysInitialize();
    setInitialize();
    psmInitialize();
    nifmInitialize(NifmServiceType_User);
    lblInitialize();
}

void userAppExit()
{
    printf("userAppExit\n");

    // backlight
    lblExit();
    // network state
    nifmExit();
    // power state
    psmExit();
    // system language...
    setExit();
    // system theme, system version...
    setsysExit();
    // system font
    plExit();

    romfsExit();

    if (nxlink_sock != -1)
        close(nxlink_sock);

    socketExit();

    appletUnlockExit();
}
