package kernel

// Describe answers the description of the kernel being configured, as
// recorded so far, its tasks holding their names and plugins alone and its
// events their types alone, for the external tests that read what a
// composition of plugins registers without starting it.
func (c *Configurator) Describe() Description { return c.kernel.description }
