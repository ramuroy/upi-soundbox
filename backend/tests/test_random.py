"""Random runs: many shopkeeper, customer, gateway and network events in a random order.

Each run drives one simulated device and the real backend through a seeded
random sequence: sales, cancels, expiries, payments of the right and of a
wrong amount, repeated and re-labelled notifications, forged notifications,
link drops, lost acknowledgements and device restarts. A small model, kept by
the test and independent of the backend's own book-keeping, says what must be
true at the end:

- every payment of the exact amount for one of the device's sales is announced
  exactly once, however many times its notification arrived (G2, G3, G5);
- nothing else is ever announced (G1, G6);
- a payment of another amount is an alert, never an announcement (G4).

A failing seed is reproducible: the sequence depends only on the seed.
"""

from __future__ import annotations

import random
from collections import Counter
from dataclasses import dataclass, field

import pytest

from conftest import Harness, Registered, eventually
from soundbox.devsim import DeviceMemory, Screen, SimDevice
from soundbox.gateways.base import PaymentEvent

STEPS = 120
AMOUNTS = (100, 4900, 12550, 99_900)


@dataclass
class Model:
    """What the test itself knows it did."""

    # payment id -> (gateway reference, amount), as first delivered with a valid signature
    payments: dict[str, tuple[str | None, int]] = field(default_factory=dict)
    event_ids: set[str] = field(default_factory=set)
    bodies: list[tuple[bytes, str]] = field(default_factory=list)  # (body, payment id)
    forged: int = 0


@dataclass
class Run:
    harness: Harness
    device: Registered
    rng: random.Random
    memory: DeviceMemory = field(default_factory=DeviceMemory)
    model: Model = field(default_factory=Model)
    sims: list[SimDevice] = field(default_factory=list)
    serial: int = 0

    @property
    def sim(self) -> SimDevice:
        return self.sims[-1]

    async def power_on(self, send_acks: bool = True) -> None:
        sim = self.harness.sim(self.device, memory=self.memory, send_acks=send_acks)
        self.sims.append(sim)
        await sim.connect()
        await sim.wait_ready()

    async def sales(self) -> list[tuple[str, str, int, str]]:
        """(sale id, gateway reference, amount, state) of every sale that got a QR."""
        return await self.harness.db(
            lambda conn: [
                tuple(row)
                for row in conn.execute(
                    "SELECT id, gateway_ref, amount, state FROM sales "
                    "WHERE device_id = ? AND gateway_ref IS NOT NULL ORDER BY id",
                    (self.device.id,),
                )
            ]
        )

    def _next(self, prefix: str) -> str:
        self.serial += 1
        return f"{prefix}_{self.serial}"

    # --- the shopkeeper ------------------------------------------------------

    async def new_sale(self) -> None:
        sim = self.sim
        if not sim.ready or sim.state is Screen.REQUESTING:
            return
        if sim.state in (Screen.SHOWING, Screen.CHECKING):
            # The keypad is locked while a QR is shown: cancel it, or wait for the server.
            await sim.cancel()
            return
        await sim.request_sale(self.rng.choice(AMOUNTS))
        await sim.wait_until(lambda d: d.state is not Screen.REQUESTING or not d.online)

    async def cancel(self) -> None:
        await self.sim.cancel()

    async def countdown(self) -> None:
        self.sim.countdown_finished()

    # --- time ----------------------------------------------------------------

    async def time_passes(self) -> None:
        self.harness.clock.advance(self.rng.choice((20, 150, 301, 700, 3700)))
        await self.harness.backend.reconciler.run_once()

    # --- the gateway ---------------------------------------------------------

    async def _post(self, payment: PaymentEvent, event_id: str) -> None:
        body = self.harness.mock.notification(payment, event_id=event_id)
        response = await self.harness.post_webhook(body)
        assert response.status_code == 200
        self.model.payments.setdefault(payment.payment_id, (payment.reference, payment.amount))
        self.model.event_ids.add(event_id)
        self.model.bodies.append((body, payment.payment_id))

    async def pay(self, *, exact: bool) -> None:
        sales = await self.sales()
        if not sales:
            return
        _, reference, amount, _ = self.rng.choice(sales)
        if not exact:
            amount += self.rng.choice((-1, 1, 100, 1000))
        payment = PaymentEvent(self._next("pay"), reference, amount, "someone@bank", None)
        await self._post(payment, self._next("evt"))

    async def orphan(self) -> None:
        names_device = self.rng.random() < 0.5
        payment = PaymentEvent(
            self._next("pay"),
            self.rng.choice((None, "MQ-NOT-OURS")),
            self.rng.choice(AMOUNTS),
            None,
            self.device.id if names_device else None,
        )
        await self._post(payment, self._next("evt"))

    async def repeat_notification(self) -> None:
        """The gateway retries: the same bytes again, freshly signed."""
        if self.model.bodies:
            body, _ = self.rng.choice(self.model.bodies)
            assert (await self.harness.post_webhook(body)).status_code == 200

    async def same_payment_new_event(self) -> None:
        """The same payment reported again under another event ID."""
        if not self.model.payments:
            return
        payment_id = self.rng.choice(sorted(self.model.payments))
        reference, amount = self.model.payments[payment_id]
        await self._post(PaymentEvent(payment_id, reference, amount, None, None), self._next("evt"))

    async def forged_notification(self) -> None:
        """An attacker who knows a live reference and the URL, but not the secret."""
        sales = await self.sales()
        if not sales:
            return
        _, reference, amount, _ = self.rng.choice(sales)
        payment = PaymentEvent(self._next("forged"), reference, amount, None, self.device.id)
        body = self.harness.mock.notification(payment, event_id=self._next("evt"))
        headers = {**self.harness.mock.signed_headers(body), "x-mock-signature": "00" * 32}
        assert (await self.harness.post_webhook(body, headers)).status_code == 401
        self.model.forged += 1

    # --- the network and the device's power ----------------------------------

    async def link_drops(self) -> None:
        await self.sim.disconnect()

    async def link_returns(self) -> None:
        if not self.sim.online:
            await self.sim.connect()
            await self.sim.wait_ready()

    async def acks_get_lost(self) -> None:
        self.sim.send_acks = not self.sim.send_acks

    async def restart(self) -> None:
        """Power cut: RAM is gone, the stored message number is not."""
        await self.sim.disconnect()
        await self.power_on(send_acks=self.sim.send_acks)

    # --- running and checking ------------------------------------------------

    async def step(self) -> None:
        actions = [
            (self.new_sale, 20),
            (lambda: self.pay(exact=True), 18),
            (lambda: self.pay(exact=False), 7),
            (self.repeat_notification, 8),
            (self.same_payment_new_event, 6),
            (self.forged_notification, 4),
            (self.orphan, 4),
            (self.cancel, 6),
            (self.countdown, 3),
            (self.time_passes, 8),
            (self.link_drops, 6),
            (self.link_returns, 7),
            (self.acks_get_lost, 2),
            (self.restart, 3),
        ]
        (action,) = self.rng.choices([a for a, _ in actions], weights=[w for _, w in actions])
        await action()

    def announced(self) -> Counter[str]:
        return Counter(a.sale for sim in self.sims for a in sim.announcements)

    async def expected(self) -> Counter[str]:
        """Sale id -> number of distinct payments of exactly its amount."""
        by_reference = {ref: (sale_id, amount) for sale_id, ref, amount, _ in await self.sales()}
        expected: Counter[str] = Counter()
        for reference, amount in self.model.payments.values():
            sale = by_reference.get(reference or "")
            if sale is not None and sale[1] == amount:
                expected[sale[0]] += 1
        return expected

    async def check_while_running(self) -> None:
        """True at every moment, not only at the end."""
        expected, announced = await self.expected(), self.announced()
        for sale_id, count in announced.items():
            assert count <= expected[sale_id], "announced a payment that was never made"
        open_sales = [s for s in await self.sales() if s[3] == "OPEN"]
        assert len(open_sales) <= 1

    async def settle(self) -> None:
        """Bring the device back with a working link and let every message through."""
        await self.sim.disconnect()
        self.sim.send_acks = True
        await self.sim.connect()
        await self.sim.wait_ready()

        async def all_acknowledged() -> bool:
            unacked = await self.harness.db(
                lambda conn: conn.execute(
                    "SELECT COUNT(*) FROM outbox WHERE acked_at IS NULL"
                ).fetchone()[0]
            )
            return unacked == 0

        await eventually(all_acknowledged)
        await self.sim.disconnect()

    async def check_at_the_end(self) -> None:
        sales = await self.sales()
        amount_of = {sale_id: amount for sale_id, _, amount, _ in sales}
        by_reference = {ref: sale_id for sale_id, ref, _, _ in sales}
        expected, announced = await self.expected(), self.announced()

        # Exactly once, from the device's point of view.
        assert announced == expected
        for sim in self.sims:
            for announcement in sim.announcements:
                assert announcement.amount == amount_of[announcement.sale]

        # A payment counts once in the books, whatever was repeated.
        assert await self.harness.count("payments") == len(self.model.payments)
        assert await self.harness.count("webhook_events") == len(self.model.event_ids)

        # A sale is paid if and only if a payment of its exact amount exists.
        for sale_id, _, _, state in sales:
            assert (state in ("PAID", "PAID_LATE")) == (expected[sale_id] > 0), sale_id
        kinds = await self.harness.db(
            lambda conn: [tuple(r) for r in conn.execute("SELECT sale_id, kind FROM payments")]
        )
        settled = Counter(sale_id for sale_id, kind in kinds if kind in ("sale", "late"))
        assert all(count == 1 for count in settled.values())
        assert set(settled) == {sale_id for sale_id, count in expected.items() if count}

        # Wrong amounts and unmatched payments that name the device are alerts, once each.
        alerts = 0
        for reference, amount in self.model.payments.values():
            sale_id = by_reference.get(reference or "")
            if sale_id is not None:
                alerts += amount != amount_of[sale_id]
        orphans_for_device = sum(1 for _, kind in kinds if kind == "orphan" and _ is None)
        device_alerts = [a for sim in self.sims for a in sim.alerts]
        assert len({a["msg"] for a in device_alerts}) == len(device_alerts)
        assert sum(a["code"] == "mismatch" for a in device_alerts) == alerts
        assert sum(a["code"] == "orphan" for a in device_alerts) <= orphans_for_device


@pytest.mark.parametrize("seed", range(10))
async def test_random_sequence_keeps_every_guarantee(harness: Harness, seed: int) -> None:
    run = Run(harness, await harness.add_device(), random.Random(seed))  # noqa: S311 - a seed
    await run.power_on()
    for _ in range(STEPS):
        await run.step()
        await run.check_while_running()
    await run.settle()
    await run.check_at_the_end()
    # The run must have exercised something, or the checks above prove nothing.
    assert run.model.payments
    assert run.sims[0].received
