#include "session.hpp"
#include <iomanip>
#include <iostream>

int main(int argc, char** argv) {
    using namespace mobilegpu::pc;
    // No implicit probing/negotiation. This inventory-only CLI does not open devices.
    if (argc == 1 || (argc==2 && std::string(argv[1])=="--help")) {
        std::cout << "MobileGPU AOA host transport\nUsage: mobilegpu-pc --list | --connect BUS-PORT\n"
                     "List USB physical paths and VID:PID without opening or negotiating devices.\n"
                     "--connect performs one explicit AOA/MCPG handshake and cleanly disconnects.\n";
        return 0;
    }
    if (argc==3 && std::string(argv[1])=="--connect") {
        try {
            auto selected=parseUsbPath(argv[2]); // no device access for invalid input
            auto backend=makeLibusbBackend();
            AoaTransport transport(*backend);
            transport.connect(selected);
            Session session(transport);
            session.start(sessionNonce(),5000);
            std::cout<<"MCPG handshake complete on "<<selected.str()<<"\n";
            session.stop(250);
            return 0;
        } catch(const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
    }
    if (argc!=2 || std::string(argv[1])!="--list") { std::cerr<<"Unknown argument (see --help)\n"; return 2; }
    try {
        auto backend = makeLibusbBackend();
        for (const auto& d: backend->enumerate()) {
            std::cout << d.path.str() << " address=" << static_cast<unsigned>(d.address)
                      << " " << std::hex << std::setfill('0') << std::setw(4) << d.vid << ":"
                      << std::setw(4) << d.pid << std::dec
                      << (isAccessory(d) ? " accessory" : "") << "\n";
        }
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << "\n"; return 1; }
}
