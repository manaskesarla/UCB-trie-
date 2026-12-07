"""xorshift32 random numbers - the same sequence as the C and C++ versions."""

MASK32 = 0xFFFFFFFF


class Rng:
    def __init__(self, seed: int):
        self.seed(seed)

    def seed(self, seed: int) -> None:
        seed &= MASK32
        self.state = seed if seed else 0x2545F491

    def next(self) -> int:
        x = self.state
        x ^= (x << 13) & MASK32
        x ^= x >> 17
        x ^= (x << 5) & MASK32
        self.state = x
        return x

    def random(self) -> float:
        """Uniform float in [0, 1)."""
        return self.next() / 4294967296.0
