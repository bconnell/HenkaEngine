/* Exercise the actual pinned ENet socket boundary without external traffic. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <enet/enet.h>

int main(void)
{
    uint8_t oversized[64],received[8],valid[]={1U,2U,3U,4U};
    memset(oversized,0x5a,sizeof(oversized));
    ENetBuffer send_buffer={.data=oversized,.dataLength=sizeof(oversized)};
    ENetBuffer receive_buffer={.data=received,.dataLength=sizeof(received)};
    ENetAddress endpoint={0};
    assert(enet_initialize()==0);
    ENetSocket receiver=enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    ENetSocket sender=enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
    assert(receiver!=ENET_SOCKET_NULL && sender!=ENET_SOCKET_NULL);
    assert(enet_address_set_host_ip(&endpoint,"127.0.0.1")==0);
    assert(enet_socket_bind(receiver,&endpoint)==0);
    assert(enet_socket_get_address(receiver,&endpoint)==0 && endpoint.port!=0U);
    assert(enet_socket_send(sender,&endpoint,&send_buffer,1U)==(int)sizeof(oversized));
    enet_uint32 condition=ENET_SOCKET_WAIT_RECEIVE;
    assert(enet_socket_wait(receiver,&condition,1000U)==0 && (condition&ENET_SOCKET_WAIT_RECEIVE));
    const int truncated=enet_socket_receive(receiver,NULL,&receive_buffer,1U);
    /* Returning a positive buffer length would accept a truncated datagram
     * as complete. ENet's checked receive contract returns -2. */
    if (truncated!=-2)
    {
        fprintf(stderr,"Truncated datagram returned %d; expected -2.\n",truncated);
        enet_socket_destroy(sender);enet_socket_destroy(receiver);enet_deinitialize();
        return 1;
    }
    send_buffer.data=valid;send_buffer.dataLength=sizeof(valid);
    assert(enet_socket_send(sender,&endpoint,&send_buffer,1U)==(int)sizeof(valid));
    condition=ENET_SOCKET_WAIT_RECEIVE;
    assert(enet_socket_wait(receiver,&condition,1000U)==0 && (condition&ENET_SOCKET_WAIT_RECEIVE));
    assert(enet_socket_receive(receiver,NULL,&receive_buffer,1U)==(int)sizeof(valid));
    assert(memcmp(received,valid,sizeof(valid))==0);
    enet_socket_destroy(sender);enet_socket_destroy(receiver);enet_deinitialize();
    puts("ENet loopback truncation rejection and subsequent valid datagram PASS");
    return 0;
}
