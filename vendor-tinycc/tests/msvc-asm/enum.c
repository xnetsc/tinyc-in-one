/* Enum constants are immediates, on every target's face. */
enum Color { RED = 3, GREEN = 5 };
int main(void)
{
    int r = 0;
    __asm {
        add r, GREEN
        add r, RED
    }
    return r == 8 ? 0 : 1;
}
