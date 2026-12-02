#include "SocketClass.h"

#ifndef TCP_LISTENER_HEADER
#define TCP_LISTENER_HEADER

namespace scribble {

class TCPListener : public SocketClass {
public:
    TCPListener();
    ~TCPListener() override;
    void resetPort(int);
    bool bind(int);
    bool listen(int);
    int accept();

private:
    int portNumber, queueList;
    bool isBinded{false}, isListening{false};
};

}  // namespace scribble

#endif
