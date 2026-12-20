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

// Pedido de saída do processo (atalho na tela inicial): ver hubRequestExitToHome.
static bool g_exitToHome = false;

void hubRequestExitToHome(void)
{
    g_exitToHome = true;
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

    // Aberto pelo atalho da tela inicial, o carregador abriria o MIL Hub de novo
    // ao voltar do main (o "+" parecia só recarregar a tela). Encerra o processo
    // aqui para voltar ao menu do console.
    if (g_exitToHome)
        svcExitProcess();
}
