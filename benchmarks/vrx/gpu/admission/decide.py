"""Price a strict priority prefix, varying only duplicate prerequisite charges."""
from dataclasses import dataclass
from statistics import median
from typing import NamedTuple

from observations import Shape
from metrics import Result, Stats, check

BUDGETS = (8_330_000, 16_670_000)
# One table of measured shapes per fresh process pair.
Trial = dict[Shape, Stats]


@dataclass(frozen=True)
class Price:
    repeats: tuple[float, ...]
    low: float
    high: float

    def at(self, sample: str) -> float:
        if sample == "median":
            return median(self.repeats)
        if sample in ("low", "high"):
            return self.low if sample == "low" else self.high
        return self.repeats[int(sample)-1]


def span(values: list[float]) -> float:
    return max(values) - min(values)


def measured(rows: list[Stats], key: str, other: str = "") -> Price:
    values = tuple(row[key] for row in rows)
    limits = list(values) + ([row[other] for row in rows] if other else [])
    return Price(values, min(limits), max(limits))


def marginal(without: list[Stats], extra: list[Stats], key: str, other: str = "") -> Price:
    # Pair by process, preserving signs for variation. A negative timing
    # difference cannot provide free budget to the next reader.
    keys = [key, other] if other else [key]
    a = [row[k] for k in keys for row in without]
    b = [row[k] for k in keys for row in extra]
    changes = [y-x for x, y in zip(a, b, strict=True)]
    noise = max(span(a), span(b))
    return Price(tuple(max(0, d) for d in changes[:len(extra)]),
                 max(0, min(changes)-noise), max(0, max(changes)+noise))


class Cost(NamedTuple):
    host: float
    gpu: float


class Choice(NamedTuple):
    views: int
    overrun: bool


def select(prices: list[Cost], budget: int) -> Choice:
    # Index zero is the mandatory view. A refusal ends the priority prefix.
    for i, price in enumerate(prices):
        if max(price) > budget:
            return Choice(max(1, i), i == 0)
    return Choice(len(prices), False)


def price_curve(readers: int, prefixes: list[Cost], producers: dict[int, Cost],
                independent: bool) -> list[Cost]:
    # The measured cost already includes one charge for every live producer.
    # Producer zero is in the mandatory closure, even for one reader.
    prices = []
    host = gpu = 0.0
    for view, total in enumerate(prefixes):
        producer, index = divmod(view, readers)
        if independent and producer and index:
            host += producers[producer].host
            gpu += producers[producer].gpu
        prices.append(Cost(total.host+host, total.gpu+gpu))
    return prices


def curves(trials: list[Trial], readers: int) -> tuple[dict[str, list[Cost]], dict[str, dict[int, Cost]]]:
    check(len(trials) == 4, "four repeats required")
    shapes = [(n, 1 + (n-1)//readers) for n in range(1, 7)]
    data = [[t[shape] for t in trials] for shape in shapes]
    axes = [(measured(rows, "active", "bare_active"), measured(rows, "gpu"),
             measured(rows, "cadence", "bare_cadence")) for rows in data]
    increments = {}
    for p in range(1, 6//readers):
        a = data[p*readers-1]
        b = [t[p*readers, p+1] for t in trials]
        increments[p] = marginal(a, b, "active", "bare_active"), marginal(a, b, "pre")
    costs: dict[str, list[Cost]] = {}
    producers: dict[str, dict[int, Cost]] = {}
    for sample in ("1", "2", "3", "4", "median", "low", "high"):
        costs[sample] = [Cost(h.at(sample), g.at(sample)) for h, g, _ in axes]
        producers[sample] = {p: Cost(h.at(sample), g.at(sample)) for p, (h, g) in increments.items()}
        if sample in ("low", "high"):
            # Separate sensitivity test on the cadence observed with and
            # without the layer. Do not mix it into the GPU timestamp price.
            costs["cadence_"+sample] = [Cost(h.at(sample), c.at(sample)) for h, _, c in axes]
            producers["cadence_"+sample] = producers[sample]
    return costs, producers


def replay(name: Result, trials: list[Trial]) -> tuple[list[Result], list[Result]]:
    readers = int(name["readers"])
    costs, producers = curves(trials, readers)
    decisions: list[Result] = []
    choices: list[Result] = []
    for budget in BUDGETS:
        case = dict(name, budget=budget)
        outcomes = {}
        for sample, full in costs.items():
            selected = []
            for independent in (True, False):
                prices = price_curve(readers, full, producers[sample], independent)
                choice = select(prices, budget)
                selected.append(choice)
                n = choice.views
                row = dict(case, sample=sample, model="independent" if independent else "once",
                           views=n, producers=1+(n-1)//readers, overrun=int(choice.overrun),
                           margin=budget-max(prices[n-1]),
                           first_refusal=1 if choice.overrun else (n+1 if n < 6 else 0))
                for i, price in enumerate(prices, 1):
                    row[f"host_margin{i}"] = budget-price.host
                    row[f"gpu_margin{i}"] = budget-price.gpu
                choices.append(row)
            outcomes[sample] = tuple(selected)
        independent_choice, once = outcomes["median"]
        stable = len(set(outcomes.values())) == 1
        # The low bound deducts the entire unchanged range from each
        # signed marginal. A persistent difference therefore needs a
        # resolved signal, and the high bound must still fit the new work.
        check(all(a.views <= b.views for a, b in outcomes.values()), "negative charge")
        verdict = "uncertain"
        if stable:
            verdict = "identical" if independent_choice == once else "changed"
        decisions.append(dict(case, independent=independent_choice.views, once=once.views,
                              overrun=int(once.overrun), structural=int(readers == 6),
                              differing_pairs=sum(outcomes[str(i)][0] != outcomes[str(i)][1]
                                                  for i in range(1, 5)),
                              status=verdict))
    return choices, decisions
