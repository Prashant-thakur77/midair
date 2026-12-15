// Tools page: the engineering tools, one after another.
import { boot } from './shell';
import { mountMotif } from './motif';
import { mountMargin, mountPlanner, mountRecords } from './tools-kit';

boot();
mountMotif();
mountMargin();
mountPlanner();
mountRecords();
