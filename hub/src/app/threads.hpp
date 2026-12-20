#pragma once
// Threads com pilha grande.
//
// No Switch, std::thread (e o brls::async do borealis) criam threads com 128 KB de
// pilha (padrão da libnx). Rede + TLS + JSON + descompressão + instalação passam
// disso com facilidade, e o resultado é um crash sem mensagem. Aqui as threads de
// trabalho do app nascem com pilha explícita via pthread (a libnx respeita
// pthread_attr_setstacksize) e são sempre encerradas com join — nunca detach,
// que a libnx não implementa.

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <pthread.h>

namespace hub {

class BigThread {
public:
    BigThread(std::function<void()> body, std::size_t stackBytes);
    ~BigThread();  // join
    BigThread(const BigThread&) = delete;
    BigThread& operator=(const BigThread&) = delete;
    bool started() const { return started_; }

private:
    static void* Entry(void* self);
    std::function<void()> body_;
    pthread_t thread_{};
    bool started_ = false;
};

// Fila de tarefas pesadas (carregar catálogo/índices, checar e instalar
// atualização), executadas em ordem numa thread de 1 MB. Substitui brls::async.
void RunHeavy(std::function<void()> task);

}  // namespace hub
