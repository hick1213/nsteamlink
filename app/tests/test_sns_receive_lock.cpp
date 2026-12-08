#include "../platforms/common/sns_backend.cpp"
#include <cassert>
#include <cstdio>
#include <thread>

// Exercise the production SNS adapter with an SDK message provider. No real
// Steam route is required to check queue ownership and release ordering.
struct ReceiveSdk {
    struct Packet : SteamNetworkingMessage_t {
        std::vector<uint8_t> bytes;
        Packet() : SteamNetworkingMessage_t{} {}
        ~Packet() = default;
    };
    sl_sns &backend;
    unsigned releases = 0;
    bool sent = false;
    bool invalid = false;

    static void release(SteamNetworkingMessage_t *message) {
        auto &sdk = *reinterpret_cast<ReceiveSdk *>(message->m_nUserData);
        if (!sdk.releases) {
            // try_lock on the owning thread is undefined; check from another
            // thread while the SDK release callback is synchronously active.
            std::thread consumer([&sdk] {
                bool acquired = sdk.backend.q->mutex.try_lock();
                assert(acquired && "SDK release ran under the receive queue lock");
                if (acquired) sdk.backend.q->mutex.unlock();
            });
            consumer.join();
        }
        ++sdk.releases;
        delete static_cast<Packet *>(message);
    }

    int ReceiveMessagesOnConnection(HSteamNetConnection handle,
                                    SteamNetworkingMessage_t **out, int max) {
        assert(handle == 1 && max == 128);
        if (sent) return 0;
        sent = true;
        for (unsigned i = 0; i < 3; ++i) {
            auto *packet = new Packet{};
            packet->bytes.assign(i == 1 ? 0 : 3, static_cast<uint8_t>(i + 1));
            packet->m_pData = packet->bytes.data();
            packet->m_cbSize = invalid && i == 1 ? -1 : static_cast<int>(packet->bytes.size());
            packet->m_nUserData = reinterpret_cast<intptr_t>(this);
            packet->m_pfnRelease = release;
            out[i] = packet;
        }
        return 3;
    }
};

int main() {
    sl_sns backend;
    backend.connection = 1;
    backend.q->state = SL_SNS_CONNECTED;
    ReceiveSdk sdk{backend};
    assert(receive_messages(&backend, &sdk));
    assert(sdk.releases == 3 && backend.stats.datagrams_received == 3);
    uint8_t out[3] = {};
    size_t received = 99;
    assert(next_datagram_size(&backend) == 3);
    assert(receive_datagram(&backend, out, 2, &received, 0) == -1);
    assert(received == 99 && next_datagram_size(&backend) == 3);
    assert(receive_datagram(&backend, out, sizeof(out), &received, 0) == 1);
    assert(received == 3 && out[0] == 1 && out[2] == 1);
    assert(receive_datagram(&backend, out, 0, &received, 0) == 1 && received == 0);
    assert(receive_datagram(&backend, out, sizeof(out), &received, 0) == 1);
    assert(received == 3 && out[0] == 3 && out[2] == 3);
    assert(receive_datagram(&backend, out, sizeof(out), &received, 0) == 0);

    ReceiveSdk invalid{backend};
    invalid.invalid = true;
    assert(!receive_messages(&backend, &invalid));
    assert(invalid.releases == 3 && backend.stats.datagrams_received == 6);
    // The valid prefix survives a rejected batch; terminal state takes priority.
    assert(next_datagram_size(&backend) == 3);
    backend.q->state = SL_SNS_FAILED;
    assert(receive_datagram(&backend, out, sizeof(out), &received, 0) == -1);
    assert(next_datagram_size(&backend) == 3);
    clear_datagrams(&backend);
    assert(backend.q->rx.empty());
    puts("PASS SNS adapter release outside lock, FIFO, capacity and terminal semantics");
}
