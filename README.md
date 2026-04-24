# Description of Work 

# Design Choices
One significant choice we made was to limit the receiving window to only one payload. We made this decision alongside the fact that we would only store the next expected packet. This choice made the implementation significantly easier as there was no necessity to process more than one packet at a time. However as a result efficiency was not maximized.

# Problems
1) One problem we had was that the reference receiver was not properly getting all the bits that were being sent. Looking at the logs it was obvious that all the packets were being received, however we noticed that some packets (although sequenced) did not have any data attached to them.
2) Another problem was that with the reference sender we were getting data that seemed to be gibberish. It also seemed that the receiver was not properly receiving our data.
3) At first we were using the ack flag to represent whether or not we were expecting acknowledgement back and assuming that the receiver would just use the fact that the ack section would be used as long as it was not 0.

# Solutions
1) Our solution was to just check to make sure that each sequenced packet had some data attached to it. If not it would be ignored.
2) We realized that we were not translating the data from the network to be properly interpreted. We added functions that would apply htons() to all appropriate fields going out and ntohs() to all appropriate fields going in.
3) We realized that this was incorrect to the protocol and switched it to represent whether an ack was incoming.
