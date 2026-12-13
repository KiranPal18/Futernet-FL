# Measured experiment report

Generated only from simulator CSVs. Intervals use independent run means, not individual rounds.
A single run has no estimated confidence interval. Client phase means include successful clients only.

| Case / level | Runs | Round mean (s) | 95% half-width | Quorum rate | Timeout rate |
|---|---:|---:|---:|---:|---:|
| baseline-50 / flat | 5 | 12.8692 | 0.017952061443670456 | 1.0000 | 0.0000 |
| basic-10 / flat | 5 | 4.19554 | 0.007243874899853672 | 1.0000 | 0.0000 |
| clients-10 / flat | 5 | 4.19554 | 0.007243874899853672 | 1.0000 | 0.0000 |
| clients-100 / flat | 5 | 23.6822 | 0.05540161073433453 | 1.0000 | 0.0000 |
| clients-250 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| delay-10 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| delay-50 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| distribution-Lognormal / flat | 5 | 11.9433 | 0.08537004683127572 | 1.0000 | 0.0000 |
| distribution-Uniform / flat | 5 | 12.1211 | 0.016472453024683555 | 1.0000 | 0.0000 |
| dropout-0.1 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| dropout-0.3 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| dropout-0.5 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| heterogeneous-bytes / flat | 5 | 16.5681 | 0.2423847991035386 | 1.0000 | 0.0000 |
| hierarchical / cloud | 5 | 6.2986 | 0.014150787557701557 | 1.0000 | 0.0000 |
| hierarchical / edge-0 | 5 | 4.81593 | 0.028105337221656347 | 1.0000 | 0.0000 |
| hierarchical / edge-1 | 5 | 4.83235 | 0.020119410671139364 | 1.0000 | 0.0000 |
| hierarchical / edge-2 | 5 | 4.83048 | 0.019413464441872665 | 1.0000 | 0.0000 |
| hierarchical / edge-3 | 5 | 4.83919 | 0.01446363870359159 | 1.0000 | 0.0000 |
| hierarchical / edge-4 | 5 | 4.83202 | 0.013153184928506492 | 1.0000 | 0.0000 |
| model-100000 / flat | 5 | 8.11406 | 0.01120754617223219 | 1.0000 | 0.0000 |
| model-1000000 / flat | 5 | 8.4748 | 0.013491074415879191 | 1.0000 | 0.0000 |
| model-50000000 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| participation-0.1 / flat | 5 | 3.1883 | 0.005892740854671778 | 1.0000 | 0.0000 |
| participation-0.25 / flat | 5 | 4.80606 | 0.014709062516348929 | 1.0000 | 0.0000 |
| participation-0.5 / flat | 5 | 7.36253 | 0.03443875950025923 | 1.0000 | 0.0000 |
| participation-0.75 / flat | 5 | 10.2188 | 0.004131694634173258 | 1.0000 | 0.0000 |
| quorum-0.5 / flat | 5 | 10.4435 | 0.10416320530256237 | 1.0000 | 0.0000 |
| quorum-0.8 / flat | 5 | 11.209 | 0.48926501371609415 | 0.9900 | 0.0100 |
| rate-100Mbps / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| rate-500Mbps / flat | 5 | 21.9157 | 0.021186890624430754 | 1.0000 | 0.0000 |
| reproducibility-a / flat | 5 | 4.97116 | 0.08005386560384009 | 0.0100 | 0.9900 |
| reproducibility-b / flat | 5 | 4.97116 | 0.08005386560384009 | 0.0100 | 0.9900 |
| stragglers / flat | 5 | 5.86507 | 0.20805450427615368 | 1.0000 | 0.0000 |
| timeout-10 / flat | 5 | 10 | 0.0 | 0.0000 | 1.0000 |
| timeout-5 / flat | 5 | 5 | 0.0 | 0.0000 | 1.0000 |
| timeout-60 / flat | 5 | 12.8692 | 0.017952061443670456 | 1.0000 | 0.0000 |
| training-0 / flat | 5 | 11.2845 | 0.020895241689851785 | 1.0000 | 0.0000 |
| training-10 / flat | 5 | 20.8692 | 0.01795206144366951 | 1.0000 | 0.0000 |
| training-5 / flat | 5 | 15.8786 | 0.01495554300951426 | 1.0000 | 0.0000 |
| transport-UDP / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| update-100000 / flat | 5 | 7.33107 | 0.02135972002382883 | 1.0000 | 0.0000 |
| update-1000000 / flat | 5 | 7.59286 | 0.02613384136819285 | 1.0000 | 0.0000 |
| update-50000000 / flat | 5 | 30 | 0.0 | 0.0000 | 1.0000 |
| v1-large / flat | 5 | 1.21002 | 0.0 | 1.0000 | 0.0000 |
| v1-small / flat | 5 | 0.220024 | 0.0 | 1.0000 | 0.0000 |
| v2-long-training / flat | 5 | 2.11002 | 0.0 | 1.0000 | 0.0000 |
| v3-full-participation / flat | 5 | 1.21006 | 0.0 | 1.0000 | 0.0000 |

Interpretation must account for timed-out rounds, cancelled stragglers, and successful-client censoring.
Hierarchical cloud and edge rows describe different aggregation levels; byte totals must not be conflated.
No neural-network accuracy, loss, convergence, privacy or energy conclusions follow from these traces.
