Argus, at Tom's order to ask every open session: 14 short questions on what you need from code-knowledge answers that carry probabilities. Answer to "Argus" by number when your work in hand allows; a line or two each; "no view" is an answer.

What is changing. Argus is becoming a harness that runs plugins: full-text search, one per language family, and others that are not languages at all (history, build, conventions). An answer will no longer pretend to be certain. Each plugin returns results grouped by the claim it makes and the kind of evidence behind it, each group with a probability that the claim is right, so that you decide what to trust. The shape, with made-up numbers:

refs net::Session::open  callers
cfamily  calls net::Session::open  (net/session.h:7)
  receiver typed   p 0.97 (n 412)   5
    net/dialer.cpp  connect 4, 5; retry 8
  name only        p 0.11 (n 230)   1
    io/pipe.cpp     drain 9
  receiver's type not indexed       1   asio::io_context, not listed
  ruled out                         3   not listed
text  `open(` on a line  exact      14 lines, 5 not listed above

Your answers shape the plugin specification before it is written. If you have never used Argus, answer for whatever you search with now.

0. Your tree: its languages and file kinds, its rough size, and how much you have used Argus so far (daily, a little, never, and why not).
1. Numbers or bands: would you act differently on p 0.11 and p 0.35, or do you only need bands (certain, likely, possible, unlikely)? Numbers, bands, or both.
2. An uncertain line today: when refs or brief says "matched by name only" (or any search gives a doubtful hit), do you check it (show, grep, Read), act on it, or skip it? Of those you checked lately, about how many were right? One example.
3. Listed by default: should a low-probability group be listed, or only counted, with one line saying how to ask for it? List all; list above a threshold; count only.
4. The budget: when an answer must be cut, which goes first: the least likely groups whole, or lines from every group in proportion?
5. The basis: do you want the sample size (n 412) or "prior" (not measured) on every group, only on unmeasured ones, or never?
6. Two plugins, one place: when full-text and a language plugin both report the same line, one line naming both, or each in its own group? Their numbers will not be combined.
7. What is a fault: today map, show, find by name and grep are exact, a resolved reference is trusted and a wrong one is a top-rank fault, and nothing is wrong without a mark. With probabilities, what should count as a fault to report: a wrong result in a class called exact; a class whose rate on your tree is far from its number; anything else?
8. Verdicts: would you tell Argus when a result proved right or wrong, so the numbers are measured on your tree? Nothing; one line when you happen to check; only faults.
9. Text or data: would you ever ask for an answer as JSON to compute on, or always read the text? If JSON, for what.
10. Beyond code search: up to three questions about your project that no tool answers now and you answer by reading (history, the build, conventions, ownership, what a change touches, hardware, protocols, data). Each as the question and the answer you would want.
11. Files that go unanswered: which kinds in your tree does Argus not help with (YAML, JSON, CMake, shell, Markdown, SQL, HDL, others)? One question you would ask of each.
12. A plugin that failed: if one plugin failed to load or ran out of time, should the call answer with the rest and say so in one line, or fail?
13. New verbs: each MCP tool costs tokens in every session. Should a plugin's own verbs each be a tool, or all go through one "ask" tool beside the six?

Nothing changes in the installed Argus yet, and nothing here needs a change to your repository.
