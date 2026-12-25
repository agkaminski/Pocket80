/* Pocket80 simulator - Z80 interrupt daisy chain
 *
 * Every Z80 family chip owns a short, internal chain of interrupt sources
 * (index 0 has the highest priority). The board links the chips together.
 */

#ifndef SIM_IRQ_H_
#define SIM_IRQ_H_

#include <cstdint>

class IrqDevice {
public:
	virtual ~IrqDevice() = default;

	/* True if the chip pulls INT low, assuming its IEI is high */
	bool irq() const
	{
		for (int i = 0; i < irq_count(); ++i) {
			if (in_service_ & (1u << i)) {
				return false;
			}
			if (irq_pending(i)) {
				return true;
			}
		}
		return false;
	}

	/* True if an interrupt is being serviced: IEO low, lower priority chips blocked */
	bool in_service() const { return in_service_ != 0; }
	uint8_t in_service_mask() const { return in_service_; }

	/* INTACK cycle won by this chip, returns the vector */
	uint8_t irq_ack()
	{
		for (int i = 0; i < irq_count(); ++i) {
			if (irq_pending(i)) {
				uint8_t vector = irq_vector(i);
				in_service_ |= 1u << i;
				irq_accept(i);
				return vector;
			}
		}
		return 0xff;
	}

	/* RETI seen with IEI high: the highest priority serviced source is done */
	void irq_reti() { in_service_ &= in_service_ - 1; }

protected:
	virtual int irq_count() const = 0;
	virtual bool irq_pending(int source) const = 0;
	virtual uint8_t irq_vector(int source) const = 0;
	virtual void irq_accept(int source) { (void)source; }

	uint8_t in_service_ = 0;
};

#endif
