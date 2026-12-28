/* Minimal PS5 reboot helper payload: asks the system service to reboot cleanly. */
int sceSystemServiceRequestReboot(void);

int main(void) {
    return sceSystemServiceRequestReboot();
}
