"""Example optional adapter. Replace this function with trusted real ML/RL code."""


def deadline_policy(observation):
    # A traffic policy demonstration, not a trained RL agent.
    return dict(participation_ratio=0.5 if observation["timeout"] else 1.0,
                minimum_success_fraction=0.8,
                round_timeout_s=max(0.1,min(100000,observation["duration_s"]*1.5)))
