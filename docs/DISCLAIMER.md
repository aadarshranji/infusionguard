# Disclaimer

InfusionGuard is a **teaching simulation** written for the QNX Global Hackathon 2026.

- It is **not a medical device** and must never be used to deliver, control or monitor any real infusion, drug or fluid.
- It is **not certified** to any medical, functional-safety or software standard (for example IEC 62304, IEC 60601, ISO 14971, IEC 61508). Nothing in this repository claims or implies compliance with any of them.
- It runs on the free, non-commercial QNX Everywhere SDP 8.0, which is **not** the safety-certified edition of QNX.
- The pump physics, thresholds and timings are invented so that faults are visible on screen within about a second. They do not describe any real product.
- Alarm priorities and latching are loosely inspired by the general idea of prioritised alarms in medical equipment. They are not an implementation of any alarm standard.
- Timing numbers in this repository were measured on a Linux development machine or in a QEMU virtual machine. They are not real-time guarantees.
- No clinical use. No patient data. Provided "as is" under the MIT License, without warranty of any kind.
